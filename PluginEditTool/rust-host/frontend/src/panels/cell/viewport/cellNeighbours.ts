import * as THREE from 'three';
import type { CellHost, CellPlacedReference, CellReferencesResult } from '../../../core/backend';
import { getGeometryBatched, referenceModelPaths, type CellGeoMap } from './cellGeometry';
import {
  buildCellMeshes, createBillboardUpdater, disposeSceneObjects, groupCellReferences, type BillboardGroup, type NifShape,
} from './cellSceneMeshes';
import type { CellTextureBinding } from './cellTextureHost';
import { isMeshPickable, setCellEffectsVisible } from './cellTextureLoad';
import { terrainCellKey } from './cellTerrain';

export const NEIGHBOUR_DEFAULT_RADIUS = 1;
export const NEIGHBOUR_GEOMETRY_CHUNK = 16;
export const NEIGHBOUR_CELLS_KEPT = 64;
export const NEIGHBOUR_MODELS_KEPT = 1500;

export type NeighbourSource = {
  references: (worldspace: string, gridX: number, gridY: number) => Promise<CellPlacedReference[]>;
  geometry: (paths: string[]) => Promise<CellGeoMap>;
};

type NeighbourHost = Pick<CellHost, 'GetPlacedReferencesAtGrid' | 'GetGeometryBatch'>;

export function createNeighbourSource(getHost: () => NeighbourHost | undefined): NeighbourSource {
  const host = (): NeighbourHost => {
    const cell = getHost();
    if (!cell) throw new Error('The cell host is not connected');
    return cell;
  };
  return {
    references: async (worldspace, gridX, gridY) => {
      const cell = host();
      const parsed = JSON.parse(await cell.GetPlacedReferencesAtGrid(worldspace, gridX, gridY)) as CellReferencesResult;
      if (parsed.error) throw new Error(parsed.error);
      return parsed.references ?? [];
    },
    geometry: async paths => {
      const cell = host();
      const parsed = await getGeometryBatched(cell, paths);
      if (parsed.error) throw new Error(parsed.error);
      return parsed.geometry;
    },
  };
}

export type NeighbourCellData = { references: CellPlacedReference[]; geometry: CellGeoMap };

function remember<K, V>(map: Map<K, V>, key: K, value: V, limit: number): void {
  map.delete(key);
  map.set(key, value);
  while (map.size > limit) {
    const oldest = map.keys().next().value as K;
    map.delete(oldest);
  }
}

export class NeighbourStore {
  private worldspace = '';
  private readonly references = new Map<string, Promise<CellPlacedReference[]>>();
  private readonly models = new Map<string, CellGeoMap[string]>();
  private queue: Promise<unknown> = Promise.resolve();

  private serial<T>(task: () => Promise<T>): Promise<T> {
    const run = this.queue.then(task, task);
    this.queue = run.catch(() => undefined);
    return run;
  }

  seed(worldspace: string, geometry: CellGeoMap): void {
    if (!worldspace) return;
    if (worldspace !== this.worldspace) {
      this.worldspace = worldspace;
      this.references.clear();
      this.models.clear();
    }
    for (const [path, entry] of Object.entries(geometry)) {
      if (!entry || 'error' in entry || this.models.has(path)) continue;
      remember(this.models, path, entry, NEIGHBOUR_MODELS_KEPT);
    }
  }

  async cell(source: NeighbourSource, worldspace: string, gridX: number, gridY: number): Promise<NeighbourCellData> {
    if (worldspace !== this.worldspace) {
      this.worldspace = worldspace;
      this.references.clear();
      this.models.clear();
    }
    const key = terrainCellKey(gridX, gridY);
    let pending = this.references.get(key);
    if (!pending) {
      pending = this.serial(() => source.references(worldspace, gridX, gridY));
      remember(this.references, key, pending, NEIGHBOUR_CELLS_KEPT);
      pending.catch(() => {
        if (this.references.get(key) === pending) this.references.delete(key);
      });
    }
    const references = await pending;
    const paths = referenceModelPaths(references);
    const geometry: CellGeoMap = {};
    const missing: string[] = [];
    for (const path of paths) {
      const cached = this.models.get(path);
      if (cached) geometry[path] = cached;
      else missing.push(path);
    }
    for (let start = 0; start < missing.length; start += NEIGHBOUR_GEOMETRY_CHUNK) {
      if (start > 0) await new Promise<void>(resolve => setTimeout(resolve, 16));
      const chunk = missing.slice(start, start + NEIGHBOUR_GEOMETRY_CHUNK);
      const fetched = await this.serial(() => source.geometry(chunk));
      for (const path of chunk) {
        const entry = fetched[path] ?? { error: 'no geometry returned' };
        geometry[path] = entry;
        remember(this.models, path, entry, NEIGHBOUR_MODELS_KEPT);
      }
    }
    return { references, geometry };
  }
}

type LoadedNeighbour = {
  root: THREE.Group;
  shapes: Map<NifShape, THREE.BufferGeometry>;
  disposables: { dispose: () => void }[];
  textures: CellTextureBinding | null;
  billboardGroups: BillboardGroup[];
  billboardCamera: THREE.Camera | null;
  billboards: ((hidden: ReadonlySet<string> | undefined) => void) | null;
};

export type NeighbourHit = { reference: CellPlacedReference; grid: { x: number; y: number }; distance: number };

export type NeighbourStreamerOptions = {
  scene: THREE.Object3D;
  origin: THREE.Vector3;
  radius: number;
  worldspace: string;
  store: NeighbourStore;
  source: NeighbourSource;
  skip: () => { x: number; y: number } | null | undefined;
  textures: () => CellTextureBinding | null;
  camera?: THREE.Camera;
  effectsVisible?: () => boolean;
  onError?: (error: unknown) => void;
};

export class NeighbourStreamer {
  private readonly cells = new Map<string, LoadedNeighbour>();
  private readonly failed = new Set<string>();
  private center: { x: number; y: number } | null = null;
  private pumping = false;
  private disposed = false;
  private readonly options: NeighbourStreamerOptions;

  constructor(options: NeighbourStreamerOptions) {
    this.options = options;
  }

  get loadedKeys(): string[] {
    return [...this.cells.keys()];
  }

  private distance(gridX: number, gridY: number): number {
    const center = this.center;
    return center ? Math.max(Math.abs(gridX - center.x), Math.abs(gridY - center.y)) : Infinity;
  }

  private next(): { x: number; y: number } | null {
    const center = this.center;
    if (!center) return null;
    const skip = this.options.skip();
    const radius = this.options.radius;
    let best: { x: number; y: number } | null = null;
    let bestDistance = Infinity;
    for (let dy = -radius; dy <= radius; dy++) {
      for (let dx = -radius; dx <= radius; dx++) {
        const x = center.x + dx;
        const y = center.y + dy;
        const key = terrainCellKey(x, y);
        if (this.cells.has(key) || this.failed.has(key) || (skip && skip.x === x && skip.y === y)) continue;
        const distance = Math.abs(dx) + Math.abs(dy);
        if (distance < bestDistance) {
          best = { x, y };
          bestDistance = distance;
        }
      }
    }
    return best;
  }

  focus(gridX: number, gridY: number): Promise<void> {
    if (this.disposed) return Promise.resolve();
    if (this.center?.x !== gridX || this.center?.y !== gridY) {
      this.center = { x: gridX, y: gridY };
      this.failed.clear();
      for (const [key, loaded] of this.cells) {
        const [x, y] = key.split(',').map(Number);
        if (this.distance(x, y) > this.options.radius + 1) this.unload(key, loaded);
      }
    }
    return this.pump();
  }

  private async pump(): Promise<void> {
    if (this.pumping) return;
    this.pumping = true;
    try {
      for (let target = this.next(); target && !this.disposed; target = this.next()) {
        const key = terrainCellKey(target.x, target.y);
        let data: NeighbourCellData;
        try {
          data = await this.options.store.cell(this.options.source, this.options.worldspace, target.x, target.y);
        } catch (error) {
          this.failed.add(key);
          this.options.onError?.(error);
          continue;
        }
        if (this.disposed) break;
        if (this.cells.has(key) || this.distance(target.x, target.y) > this.options.radius) continue;
        await new Promise<void>(resolve => setTimeout(resolve, 16));
        const skip = this.options.skip();
        if (
          this.disposed
          || this.cells.has(key)
          || this.distance(target.x, target.y) > this.options.radius
          || (skip && skip.x === target.x && skip.y === target.y)
        ) continue;
        this.load(key, data);
      }
    } finally {
      this.pumping = false;
    }
  }

  private load(key: string, data: NeighbourCellData): void {
    const root = new THREE.Group();
    root.name = `neighbour ${key}`;
    const groups = groupCellReferences(data.references, data.geometry);
    groups.placeholders.length = 0;
    const shapes = new Map<NifShape, THREE.BufferGeometry>();
    const textures = this.options.textures();
    const build = buildCellMeshes(root, groups, data.geometry, this.options.origin, shapes, textures, true);
    root.traverse(object => {
      if (!(object instanceof THREE.InstancedMesh)) return;
      object.computeBoundingSphere();
      object.frustumCulled = true;
    });
    const loaded: LoadedNeighbour = {
      root, shapes, disposables: build.disposables, textures,
      billboardGroups: build.billboardGroups, billboardCamera: null, billboards: null,
    };
    this.bindBillboards(loaded);
    // Constraint: a cell arrives after the lights were applied, so it takes the Effects toggle here.
    setCellEffectsVisible(root, this.options.effectsVisible?.() ?? false);
    this.cells.set(key, loaded);
    this.options.scene.add(root);
  }

  private unload(key: string, loaded: LoadedNeighbour): void {
    this.cells.delete(key);
    this.options.scene.remove(loaded.root);
    loaded.disposables.forEach(item => item.dispose());
    disposeSceneObjects(loaded.root, new Set());
    for (const geometry of loaded.shapes.values()) geometry.dispose();
    loaded.shapes.clear();
    loaded.textures?.release();
  }

  setRadius(radius: number): Promise<void> {
    if (this.disposed || radius === this.options.radius) return Promise.resolve();
    this.options.radius = radius;
    this.failed.clear();
    for (const [key, loaded] of this.cells) {
      const [x, y] = key.split(',').map(Number);
      if (this.distance(x, y) > radius) this.unload(key, loaded);
    }
    return this.pump();
  }

  pick(raycaster: THREE.Raycaster): NeighbourHit | null {
    let best: NeighbourHit | null = null;
    for (const [key, loaded] of this.cells) {
      for (const hit of raycaster.intersectObject(loaded.root, true)) {
        const reference = hit.instanceId == null || !isMeshPickable(hit.object as THREE.Mesh)
          ? undefined
          : (hit.object.userData.refs as CellPlacedReference[] | undefined)?.[hit.instanceId];
        if (!reference) continue;
        if (!best || hit.distance < best.distance) {
          const [x, y] = key.split(',').map(Number);
          best = { reference, grid: { x, y }, distance: hit.distance };
        }
        break;
      }
    }
    return best;
  }

  updateBillboards(): void {
    for (const loaded of this.cells.values()) loaded.billboards?.(undefined);
  }

  setCamera(camera: THREE.Camera | undefined): void {
    this.options.camera = camera;
    for (const loaded of this.cells.values()) this.bindBillboards(loaded);
  }

  private bindBillboards(loaded: LoadedNeighbour): void {
    const camera = this.options.camera ?? null;
    if (loaded.billboardCamera === camera && (loaded.billboards || !camera)) return;
    loaded.billboardCamera = camera;
    loaded.billboards = camera && loaded.billboardGroups.length > 0
      ? createBillboardUpdater(loaded.billboardGroups, camera, this.options.origin)
      : null;
  }

  dispose(): void {
    this.disposed = true;
    for (const [key, loaded] of this.cells) this.unload(key, loaded);
  }
}
