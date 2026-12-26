import * as THREE from 'three';
import type { NifGeo } from '../../nif/nifGeo';
import type { CellGeoMap } from './cellGeometry';
import type { CellTextureBinding } from './cellTextureHost';
import { shapeMapPaths, shapeMaterialPlan, shapeTextureTiling } from './cellTextureLoad';
import { distantTileKey, type DistantTile } from './cellDistantLand';

const DISTANT_OBJECT_YIELD_MS = 24;

export function distantObjectPathFromTerrainTexture(
  texture: string,
  level: number,
  originX: number,
  originY: number,
): string | null {
  const normalized = texture.trim().replace(/\\/g, '/');
  const match = /(?:^|\/)terrain\/([^/]+)\/[^/]+$/i.exec(normalized);
  if (!match) return null;
  const world = match[1];
  return `terrain/${world}/objects/${world}.${level}.${originX}.${originY}.bto`;
}

export function tileOverlapsRange(
  originX: number,
  originY: number,
  level: number,
  center: { x: number; y: number } | null,
  nearRadius: number,
): boolean {
  if (!center || nearRadius < 0) return false;
  const minX = originX;
  const maxX = originX + level - 1;
  const minY = originY;
  const maxY = originY + level - 1;
  return maxX >= center.x - nearRadius
    && minX <= center.x + nearRadius
    && maxY >= center.y - nearRadius
    && minY <= center.y + nearRadius;
}

type LoadedObjectTile = {
  originX: number;
  originY: number;
  level: number;
  root: THREE.Group;
  disposables: { dispose: () => void }[];
  textures: CellTextureBinding | null;
};

export type DistantObjectOptions = {
  group: THREE.Group;
  origin: THREE.Vector3;
  nearRadius: number;
  loadGeometry?: (paths: string[]) => Promise<CellGeoMap>;
  textures: () => CellTextureBinding | null;
};

function buildBtoTileGroup(
  tile: DistantTile,
  geo: NifGeo,
  origin: THREE.Vector3,
  textures: CellTextureBinding | null,
  modelPath: string,
): { root: THREE.Group; disposables: { dispose: () => void }[] } {
  const root = new THREE.Group();
  root.name = `distant objects ${distantTileKey(tile.originX, tile.originY)}`;
  // BTO shape transforms already bake (originX * 4096, originY * 4096, 0) into decoded vertices.
  root.position.set(-origin.x, -origin.y, -origin.z);
  const disposables: { dispose: () => void }[] = [];
  for (const shape of geo.shapes) {
    if (!shape.verts.length || !shape.tris.length) continue;
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute('position', new THREE.Float32BufferAttribute(shape.verts, 3));
    if (shape.uvs.length > 0) geometry.setAttribute('uv', new THREE.Float32BufferAttribute(shape.uvs, 2));
    geometry.setIndex(shape.tris);
    if (shape.normals.length === shape.verts.length) {
      geometry.setAttribute('normal', new THREE.Float32BufferAttribute(shape.normals, 3));
    } else {
      geometry.computeVertexNormals();
    }
    if (shape.vertexColors?.length) {
      geometry.setAttribute('color', new THREE.Float32BufferAttribute(shape.vertexColors, 4));
    }
    geometry.computeBoundingSphere();
    const maps = shapeMapPaths(shape);
    const plan = shapeMaterialPlan(shape, false);
    const isAlphaTested = /obj-at|alpha|tree|leaf|foliage/i.test(shape.name);
    const material = new THREE.MeshStandardMaterial({
      color: 0x9aa0aa,
      metalness: plan.metalness,
      roughness: plan.roughness,
      side: THREE.DoubleSide,
      alphaTest: isAlphaTested ? 0.5 : (plan.alphaTest ?? 0),
      transparent: plan.transparent,
      opacity: plan.opacity,
      vertexColors: false,
    });
    if (shape.uvs.length > 0 && textures && maps.diffuse) {
      textures.requestMap(material, 'map', modelPath, maps.diffuse, 'plain', shapeTextureTiling(shape));
    }
    const mesh = new THREE.Mesh(geometry, material);
    mesh.frustumCulled = true;
    root.add(mesh);
    disposables.push(geometry, material);
  }
  return { root, disposables };
}

export class DistantObjectStreamer {
  private readonly loaded = new Map<string, LoadedObjectTile | null>();
  private readonly queued = new Map<string, DistantTile>();
  private readonly inFlight = new Map<string, number>();
  private nextToken = 0;
  private center: { x: number; y: number } | null = null;
  private nearRadius: number;
  private loadGeometry: ((paths: string[]) => Promise<CellGeoMap>) | undefined;
  private pumping = false;
  private disposed = false;
  private readonly options: DistantObjectOptions;

  constructor(options: DistantObjectOptions) {
    this.options = options;
    this.nearRadius = options.nearRadius;
    this.loadGeometry = options.loadGeometry;
  }

  get loadedKeys(): string[] {
    return [...this.loaded].filter(([, tile]) => tile !== null).map(([key]) => key);
  }

  setLoadGeometry(next: ((paths: string[]) => Promise<CellGeoMap>) | undefined): void {
    this.loadGeometry = next;
    if (next && !this.disposed && this.queued.size > 0) void this.pump();
  }

  focus(cellX: number, cellY: number): void {
    if (this.disposed) return;
    if (this.center?.x === cellX && this.center?.y === cellY) return;
    this.center = { x: cellX, y: cellY };
    this.syncVisibility();
  }

  setNearRadius(nearRadius: number): void {
    if (nearRadius === this.nearRadius) return;
    this.nearRadius = nearRadius;
    this.syncVisibility();
  }

  enqueueTile(tile: DistantTile): void {
    if (this.disposed) return;
    const key = distantTileKey(tile.originX, tile.originY);
    if (this.loaded.has(key) || this.queued.has(key) || this.inFlight.has(key)) return;
    this.queued.set(key, tile);
    void this.pump();
  }

  unloadTile(key: string): void {
    this.queued.delete(key);
    this.inFlight.delete(key);
    const entry = this.loaded.get(key);
    this.loaded.delete(key);
    if (!entry) return;
    this.options.group.remove(entry.root);
    entry.disposables.forEach(item => item.dispose());
    entry.textures?.release();
  }

  private syncVisibility(): void {
    for (const entry of this.loaded.values()) {
      if (!entry) continue;
      entry.root.visible = !tileOverlapsRange(entry.originX, entry.originY, entry.level, this.center, this.nearRadius);
    }
  }

  private async pump(): Promise<void> {
    if (this.pumping || !this.loadGeometry) return;
    this.pumping = true;
    try {
      while (!this.disposed && this.queued.size > 0 && this.loadGeometry) {
        const loader = this.loadGeometry;
        const nextEntry = this.queued.entries().next().value as [string, DistantTile];
        const [key, tile] = nextEntry;
        this.queued.delete(key);
        if (this.loaded.has(key) || this.inFlight.has(key)) continue;
        const btoPath = distantObjectPathFromTerrainTexture(tile.texture, tile.level, tile.originX, tile.originY);
        if (!btoPath) {
          this.loaded.set(key, null);
          continue;
        }
        const token = ++this.nextToken;
        this.inFlight.set(key, token);
        let map: CellGeoMap;
        try {
          map = await loader([btoPath]);
        } catch {
          if (this.inFlight.get(key) === token) {
            this.inFlight.delete(key);
            if (!this.disposed) this.loaded.set(key, null);
          }
          continue;
        }
        if (this.disposed) return;
        if (this.inFlight.get(key) !== token) continue;
        this.inFlight.delete(key);
        const entry = map[btoPath];
        if (!entry || 'error' in entry || !entry.shapes.length) {
          this.loaded.set(key, null);
          continue;
        }
        const textures = this.options.textures();
        const built = buildBtoTileGroup(tile, entry, this.options.origin, textures, btoPath);
        built.root.visible = !tileOverlapsRange(tile.originX, tile.originY, tile.level, this.center, this.nearRadius);
        this.loaded.set(key, {
          originX: tile.originX,
          originY: tile.originY,
          level: tile.level,
          root: built.root,
          disposables: built.disposables,
          textures,
        });
        this.options.group.add(built.root);
        await new Promise<void>(resolve => setTimeout(resolve, DISTANT_OBJECT_YIELD_MS));
      }
    } finally {
      this.pumping = false;
    }
  }

  dispose(): void {
    this.disposed = true;
    this.queued.clear();
    this.inFlight.clear();
    for (const key of [...this.loaded.keys()]) this.unloadTile(key);
  }
}
