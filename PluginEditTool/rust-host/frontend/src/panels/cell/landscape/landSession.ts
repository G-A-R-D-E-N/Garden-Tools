import * as THREE from 'three';
import {
  applyColorBrush, applyHeightBrush, displayColors, heightAt, isHeightTool, paintTexture, snapHeights,
  stepsRepresentable, type Brush, type LandTool,
} from './landBrush';
import { TEXTURE_LIMIT, paintPayload, quadrantSlots, type LandPaintData, type QuadrantSlots } from './landModel';
import type { LandPaintPayload } from '../../../core/hosts/cell';
import { errorText } from '../../../core/errors';
import { buildTerrainMesh, brushRing, type TerrainMesh } from './landTerrainMesh';

export interface LandscapeHost {
  scene: THREE.Scene;
  camera: THREE.Camera;
  canvas: HTMLCanvasElement;
  controls: { enabled: boolean };
  worldCenter: THREE.Vector3;
  paneActive: () => boolean;
}

export interface LandscapeData {
  origin: { x: number; y: number };
  heights: number[];
  paint: LandPaintData | null;
}

export interface LandscapeSettings {
  active: boolean;
  tool: LandTool;
  brush: Brush;
  texture: { key: string; name: string } | null;
  color: [number, number, number];
}

export type LandscapeChange =
  | { kind: 'heights'; heights: number[] }
  | { kind: 'paint'; payload: LandPaintPayload; paint: LandPaintData };

export interface LandscapeCallbacks {
  settings: () => LandscapeSettings;
  commit: (change: LandscapeChange) => Promise<string | null>;
  slots: (slots: QuadrantSlots[]) => void;
  notify: (text: string) => void;
  toggle: () => void;
  texture?: (key: string) => Promise<THREE.Texture | null>;
}

const clonePaint = (paint: LandPaintData): LandPaintData => ({
  ...paint,
  colors: paint.colors.slice(),
  layers: paint.layers.map(layer => ({ ...layer, alpha: layer.alpha === null ? null : layer.alpha.slice() })),
});

interface Stroke {
  tool: LandTool;
  target: number;
  changed: boolean;
  before: { work: number[]; heights: number[]; paint: LandPaintData | null };
}

export class LandscapeSession {
  private data: LandscapeData | null = null;
  private work: number[] = [];
  private terrain: TerrainMesh | null = null;
  private readonly ring = brushRing();
  private readonly raycaster = new THREE.Raycaster();
  private readonly mount: HTMLElement;
  private stroke: Stroke | null = null;
  private readonly textures = new Map<string, THREE.Texture>();
  private readonly requested = new Set<string>();
  private saving = false;
  private disposed = false;
  private readonly host: LandscapeHost;
  private readonly calls: LandscapeCallbacks;

  constructor(host: LandscapeHost, calls: LandscapeCallbacks) {
    this.host = host;
    this.calls = calls;
    this.mount = host.canvas.parentElement ?? host.canvas;
    host.scene.add(this.ring);
    this.mount.addEventListener('pointerdown', this.onDown, true);
    this.mount.addEventListener('pointermove', this.onMove, true);
    this.mount.addEventListener('pointerup', this.onUp, true);
    window.addEventListener('keydown', this.onKey);
  }

  setData(data: LandscapeData | null): void {
    this.data = data === null ? null : { ...data, heights: data.heights.slice(), paint: data.paint === null ? null : clonePaint(data.paint) };
    this.work = this.data === null ? [] : this.data.heights.slice();
    this.terrain?.dispose();
    if (this.terrain) this.host.scene.remove(this.terrain.root);
    this.terrain = null;
    if (this.data !== null) {
      this.terrain = buildTerrainMesh(this.data.origin, this.host.worldCenter, this.data.heights, this.shade());
      this.paintTerrain();
      this.host.scene.add(this.terrain.root);
      this.fetchTextures();
    }
    this.refresh();
    this.calls.slots(this.data?.paint ? quadrantSlots(this.data.paint.layers) : []);
  }

  refresh(): void {
    const { active, brush } = this.calls.settings();
    if (this.terrain) this.terrain.root.visible = active;
    this.ring.scale.setScalar(Math.max(1, brush.radius));
    if (!active) this.ring.visible = false;
  }

  dispose(): void {
    this.disposed = true;
    this.mount.removeEventListener('pointerdown', this.onDown, true);
    this.mount.removeEventListener('pointermove', this.onMove, true);
    this.mount.removeEventListener('pointerup', this.onUp, true);
    window.removeEventListener('keydown', this.onKey);
    this.host.controls.enabled = true;
    this.host.scene.remove(this.ring);
    this.ring.geometry.dispose();
    (this.ring.material as THREE.Material).dispose();
    if (this.terrain) {
      this.host.scene.remove(this.terrain.root);
      this.terrain.dispose();
    }
  }

  private shade(): number[] {
    const paint = this.data?.paint;
    return displayColors(paint?.layers ?? [], paint?.colors ?? new Array<number>(33 * 33 * 3).fill(255));
  }

  private paintTerrain(): void {
    const data = this.data;
    if (!this.terrain || !data) return;
    this.terrain.update(data.heights, this.shade(), data.paint, this.textures);
  }

  private fetchTextures(): void {
    const load = this.calls.texture;
    if (!load || !this.data?.paint) return;
    for (const layer of this.data.paint.layers) {
      const key = layer.texture;
      if (key === null || this.requested.has(key)) continue;
      this.requested.add(key);
      void load(key).then(texture => {
        if (this.disposed || !texture) return;
        this.textures.set(key, texture);
        this.paintTerrain();
      }, () => undefined);
    }
  }

  private pick(event: PointerEvent): { spot: { x: number; y: number }; point: THREE.Vector3 } | null {
    if (!this.terrain || !this.data) return null;
    const rect = this.host.canvas.getBoundingClientRect();
    const ndc = new THREE.Vector2(((event.clientX - rect.left) / rect.width) * 2 - 1, -((event.clientY - rect.top) / rect.height) * 2 + 1);
    this.raycaster.setFromCamera(ndc, this.host.camera);
    const hit = this.raycaster.intersectObject(this.terrain.mesh, false)[0];
    if (!hit) return null;
    const wc = this.host.worldCenter;
    return { spot: { x: hit.point.x + wc.x - this.data.origin.x, y: hit.point.y + wc.y - this.data.origin.y }, point: hit.point };
  }

  private readonly onKey = (event: KeyboardEvent): void => {
    if (event.key.toLowerCase() !== 'h' || event.ctrlKey || event.altKey || event.shiftKey || event.metaKey) return;
    if (!this.host.paneActive()) return;
    const tag = (event.target as HTMLElement | null)?.tagName;
    if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return;
    event.preventDefault();
    this.calls.toggle();
  };

  private readonly onDown = (event: PointerEvent): void => {
    const settings = this.calls.settings();
    if (this.disposed || !settings.active || event.button !== 0 || event.altKey || !this.data) return;
    const hit = this.pick(event);
    if (!hit) return;
    event.stopPropagation();
    event.preventDefault();
    if (this.saving) {
      this.calls.notify('Still saving the last stroke.');
      return;
    }
    const tool = settings.tool;
    if (tool === 'texture' && (!settings.texture || !this.data.paint)) {
      this.calls.notify(this.data.paint ? 'Pick a landscape texture first.' : 'This cell has no paint data to edit.');
      return;
    }
    if ((tool === 'color' || tool === 'texture') && !this.data.paint) {
      this.calls.notify('This cell has no paint data to edit.');
      return;
    }
    this.stroke = {
      tool, target: heightAt(this.work, hit.spot), changed: false,
      before: { work: this.work.slice(), heights: this.data.heights.slice(), paint: this.data.paint ? clonePaint(this.data.paint) : null },
    };
    this.host.controls.enabled = false;
    this.host.canvas.setPointerCapture?.(event.pointerId);
    this.dab(hit.spot, settings);
  };

  private readonly onMove = (event: PointerEvent): void => {
    const settings = this.calls.settings();
    if (this.disposed || !settings.active) return;
    const hit = this.pick(event);
    this.ring.visible = hit !== null;
    if (hit) this.ring.position.set(hit.point.x, hit.point.y, hit.point.z + 4);
    if (!this.stroke) return;
    event.stopPropagation();
    if (hit) this.dab(hit.spot, settings);
  };

  private readonly onUp = (event: PointerEvent): void => {
    const stroke = this.stroke;
    if (!stroke) return;
    event.stopPropagation();
    this.stroke = null;
    this.host.controls.enabled = true;
    this.host.canvas.releasePointerCapture?.(event.pointerId);
    if (stroke.changed) void this.save(stroke);
  };

  private dab(spot: { x: number; y: number }, settings: LandscapeSettings): void {
    const stroke = this.stroke;
    const data = this.data;
    if (!stroke || !data || !this.terrain) return;
    if (isHeightTool(stroke.tool)) {
      const previous = this.work.slice();
      if (!applyHeightBrush(this.work, stroke.tool, spot, settings.brush, stroke.target)) return;
      const snapped = snapHeights(this.work);
      if (!stepsRepresentable(snapped)) {
        this.work = previous;
        this.calls.notify('That would make a slope the heightmap cannot store.');
        return;
      }
      data.heights = snapped;
      stroke.changed = true;
    } else if (data.paint && stroke.tool === 'color') {
      const colors = data.paint.colors.slice();
      if (!applyColorBrush(colors, settings.color, spot, settings.brush)) return;
      data.paint.colors = colors;
      stroke.changed = true;
    } else if (data.paint && settings.texture) {
      const result = paintTexture(data.paint.layers, settings.texture.key, settings.texture.name, spot, settings.brush);
      if (result.blocked.length > 0) {
        this.calls.notify(`Quadrant ${result.blocked.join(', ')} is at the ${TEXTURE_LIMIT} texture limit.`);
      }
      if (!result.changed) return;
      data.paint.layers = result.layers;
      stroke.changed = true;
      this.calls.slots(quadrantSlots(result.layers));
    }
    this.paintTerrain();
    this.fetchTextures();
  }

  private async save(stroke: Stroke): Promise<void> {
    const data = this.data;
    if (!data) return;
    this.saving = true;
    let failure: string | null;
    try {
      if (isHeightTool(stroke.tool)) {
        failure = await this.calls.commit({ kind: 'heights', heights: data.heights.slice() });
      } else if (data.paint) {
        const parts = stroke.tool === 'color' ? { colors: true } : { layers: true };
        failure = await this.calls.commit({ kind: 'paint', payload: paintPayload(data.paint, parts), paint: clonePaint(data.paint) });
        if (failure === null && stroke.tool === 'color') data.paint.hasColors = true;
      } else failure = null;
    } catch (error) {
      failure = errorText(error);
    }
    this.saving = false;
    if (this.disposed || failure === null) return;
    this.calls.notify(failure);
    if (this.data !== data) return;
    // A refused stale base is never restored; the brush stays off until the reload delivers the terrain.
    if (/CellLandStale/.test(failure)) {
      this.setData(null);
      return;
    }
    this.work = stroke.before.work;
    data.heights = stroke.before.heights;
    data.paint = stroke.before.paint;
    this.paintTerrain();
    this.calls.slots(data.paint ? quadrantSlots(data.paint.layers) : []);
  }
}
