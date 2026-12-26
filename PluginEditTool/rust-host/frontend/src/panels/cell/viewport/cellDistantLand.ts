import * as THREE from 'three';
import { getCell } from '../../../core/backend';
import { TERRAIN_CELL_UNITS, TERRAIN_FALLBACK_COLOR, type TerrainTextures } from './cellTerrain';

export const DISTANT_LEVEL = 4;
export const DISTANT_SAMPLES_PER_CELL = 4;
export const DISTANT_DEFAULT_RADIUS = 20;
export const DISTANT_RETRY_MS = 5000;

export type DistantTile = {
  level: number;
  originX: number;
  originY: number;
  side: number;
  heights: Float32Array;
  colors: Uint8Array;
  texture: string;
};

type RawTile = {
  level?: number; originX?: number; originY?: number; side?: number; landCells?: number; malformedCells?: number;
  heights?: string; colors?: string; texture?: string;
};

function decodeBase64(text: string): Uint8Array {
  const binary = atob(text);
  const bytes = new Uint8Array(binary.length);
  for (let i = 0; i < binary.length; i++) bytes[i] = binary.charCodeAt(i);
  return bytes;
}

export type ParsedDistantTile = { tile: DistantTile | null; malformedCells: number };

export function parseDistantTile(json: string): ParsedDistantTile {
  const raw = JSON.parse(json) as RawTile;
  const malformedCells = raw.malformedCells ?? 0;
  if (!raw.landCells) return { tile: null, malformedCells };
  if (!raw.side || !raw.heights || !raw.colors) throw new Error('The distant land tile has no heights or colours');
  const count = raw.side * raw.side;
  const heightBytes = decodeBase64(raw.heights);
  const colors = decodeBase64(raw.colors);
  if (heightBytes.length !== count * 4 || colors.length !== count * 3) {
    throw new Error(`The distant land tile's heights or colours do not fit a ${raw.side} by ${raw.side} grid`);
  }
  return {
    tile: {
      level: raw.level ?? DISTANT_LEVEL,
      originX: raw.originX ?? 0,
      originY: raw.originY ?? 0,
      side: raw.side,
      heights: new Float32Array(heightBytes.buffer),
      colors,
      texture: raw.texture ?? '',
    },
    malformedCells,
  };
}

export function distantTileKey(x: number, y: number): string {
  return `${x},${y}`;
}

export function distantTileOrigin(cell: number, level: number): number {
  return Math.floor(cell / level) * level;
}

export function wantedDistantTiles(centerX: number, centerY: number, radius: number, level: number): { x: number; y: number }[] {
  const tiles: { x: number; y: number; distance: number }[] = [];
  const half = level / 2;
  for (let y = distantTileOrigin(centerY - radius, level); y <= centerY + radius; y += level) {
    for (let x = distantTileOrigin(centerX - radius, level); x <= centerX + radius; x += level) {
      tiles.push({ x, y, distance: Math.hypot(x + half - centerX - 0.5, y + half - centerY - 0.5) });
    }
  }
  tiles.sort((a, b) => a.distance - b.distance);
  return tiles.map(({ x, y }) => ({ x, y }));
}

export type HiddenCell = (cellX: number, cellY: number) => boolean;

export function distantTileIndex(tile: DistantTile, hidden: HiddenCell): Uint32Array {
  const quads = tile.side - 1;
  const out: number[] = [];
  for (let row = 0; row < quads; row++) {
    const cellY = tile.originY + Math.floor(row / DISTANT_SAMPLES_PER_CELL);
    for (let col = 0; col < quads; col++) {
      const cellX = tile.originX + Math.floor(col / DISTANT_SAMPLES_PER_CELL);
      if (hidden(cellX, cellY)) continue;
      const a = row * tile.side + col;
      const b = a + 1;
      const c = a + tile.side;
      const d = c + 1;
      if ([a, b, c, d].some(v => Number.isNaN(tile.heights[v]))) continue;
      out.push(a, b, d, a, d, c);
    }
  }
  return Uint32Array.from(out);
}

export function buildDistantGeometry(tile: DistantTile, origin: THREE.Vector3, hidden: HiddenCell): THREE.BufferGeometry {
  const count = tile.side * tile.side;
  const spacing = TERRAIN_CELL_UNITS / DISTANT_SAMPLES_PER_CELL;
  const positions = new Float32Array(count * 3);
  const uvs = new Float32Array(count * 2);
  const span = tile.side - 1;
  for (let row = 0; row < tile.side; row++) {
    for (let col = 0; col < tile.side; col++) {
      const v = row * tile.side + col;
      const height = tile.heights[v];
      positions[v * 3] = tile.originX * TERRAIN_CELL_UNITS + col * spacing - origin.x;
      positions[v * 3 + 1] = tile.originY * TERRAIN_CELL_UNITS + row * spacing - origin.y;
      positions[v * 3 + 2] = (Number.isNaN(height) ? 0 : height) - origin.z;
      uvs[v * 2] = col / span;
      uvs[v * 2 + 1] = 1 - row / span;
    }
  }
  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute('position', new THREE.BufferAttribute(positions, 3));
  geometry.setAttribute('uv', new THREE.BufferAttribute(uvs, 2));
  geometry.setAttribute('color', new THREE.BufferAttribute(tile.colors, 3, true));
  geometry.setIndex(new THREE.BufferAttribute(distantTileIndex(tile, hidden), 1));
  geometry.computeVertexNormals();
  geometry.computeBoundingSphere();
  return geometry;
}

type LoadedTile = { tile: DistantTile; mesh: THREE.Mesh; releaseTexture?: () => void };

export type DistantLandOptions = {
  group: THREE.Group;
  origin: THREE.Vector3;
  radius: number;
  nearRadius: number;
  fetchTile: (level: number, originX: number, originY: number) => Promise<string>;
  textures: TerrainTextures;
  onTileLoaded?: (tile: DistantTile) => void;
  onTileUnloaded?: (key: string) => void;
  onError?: (error: unknown) => void;
  onMalformed?: (count: number, originX: number, originY: number) => void;
};

export class DistantLandStreamer {
  private readonly tiles = new Map<string, LoadedTile | null>();
  private readonly failed = new Map<string, number>();
  private center: { x: number; y: number } | null = null;
  private pumping = false;
  private disposed = false;
  private readonly options: DistantLandOptions;

  constructor(options: DistantLandOptions) {
    this.options = options;
  }

  get loadedKeys(): string[] {
    return [...this.tiles].filter(([, loaded]) => loaded !== null).map(([key]) => key);
  }

  get failedKeys(): string[] {
    return [...this.failed.keys()];
  }

  private readonly hidden: HiddenCell = (cellX, cellY) => {
    const center = this.center;
    if (!center) return false;
    return Math.abs(cellX - center.x) <= this.options.nearRadius && Math.abs(cellY - center.y) <= this.options.nearRadius;
  };

  private wanted(): { x: number; y: number }[] {
    if (!this.center) return [];
    return wantedDistantTiles(this.center.x, this.center.y, this.options.radius, DISTANT_LEVEL);
  }

  focus(cellX: number, cellY: number): Promise<void> {
    if (this.disposed) return Promise.resolve();
    if (this.center && this.center.x === cellX && this.center.y === cellY) {
      return this.retryDue() ? this.pump() : Promise.resolve();
    }
    this.center = { x: cellX, y: cellY };
    const keep = new Set(wantedDistantTiles(cellX, cellY, this.options.radius + DISTANT_LEVEL, DISTANT_LEVEL)
      .map(t => distantTileKey(t.x, t.y)));
    const wanted = new Set(this.wanted().map(t => distantTileKey(t.x, t.y)));
    for (const key of [...this.failed.keys()]) {
      if (!wanted.has(key)) this.failed.delete(key);
    }
    for (const key of [...this.tiles.keys()]) {
      if (!keep.has(key)) this.unload(key);
    }
    this.reindex();
    return this.pump();
  }

  setNearRadius(nearRadius: number): void {
    if (nearRadius === this.options.nearRadius) return;
    this.options.nearRadius = nearRadius;
    this.reindex();
  }

  private reindex(): void {
    for (const loaded of this.tiles.values()) {
      if (loaded) loaded.mesh.geometry.setIndex(new THREE.BufferAttribute(distantTileIndex(loaded.tile, this.hidden), 1));
    }
  }

  private isWanted(x: number, y: number): boolean {
    return this.wanted().some(t => t.x === x && t.y === y);
  }

  private retryDue(): boolean {
    const now = Date.now();
    for (const failedAt of this.failed.values()) {
      if (now - failedAt >= DISTANT_RETRY_MS) return true;
    }
    return false;
  }

  private async pump(): Promise<void> {
    if (this.pumping) return;
    this.pumping = true;
    try {
      for (;;) {
        if (this.disposed) return;
        const now = Date.now();
        const next = this.wanted().find(t => {
          const key = distantTileKey(t.x, t.y);
          const failedAt = this.failed.get(key);
          return !this.tiles.has(key) && (failedAt === undefined || now - failedAt >= DISTANT_RETRY_MS);
        });
        if (!next) return;
        const key = distantTileKey(next.x, next.y);
        let parsed: ParsedDistantTile;
        try {
          parsed = parseDistantTile(await this.options.fetchTile(DISTANT_LEVEL, next.x, next.y));
        } catch (error) {
          if (this.isWanted(next.x, next.y)) this.failed.set(key, Date.now());
          this.options.onError?.(error);
          continue;
        }
        this.failed.delete(key);
        if (this.disposed) return;
        if (!this.isWanted(next.x, next.y)) continue;
        if (parsed.malformedCells > 0) this.options.onMalformed?.(parsed.malformedCells, next.x, next.y);
        this.load(key, parsed.tile);
      }
    } finally {
      this.pumping = false;
    }
  }

  private load(key: string, tile: DistantTile | null): void {
    if (!tile) {
      this.tiles.set(key, null);
      return;
    }
    const material = new THREE.MeshStandardMaterial({ color: TERRAIN_FALLBACK_COLOR, vertexColors: true, roughness: 1 });
    const mesh = new THREE.Mesh(buildDistantGeometry(tile, this.options.origin, this.hidden), material);
    mesh.name = `distant land ${key}`;
    mesh.userData.distantTile = key;
    const loaded: LoadedTile = { tile, mesh };
    this.tiles.set(key, loaded);
    this.options.group.add(mesh);
    this.options.onTileLoaded?.(tile);
    if (!tile.texture) return;
    const lease = this.options.textures.acquireLease?.(tile.texture);
    const promise = lease ? lease.promise : this.options.textures.acquire(tile.texture);
    loaded.releaseTexture = lease ? lease.release : () => this.options.textures.release(tile.texture);
    void promise.then(texture => {
      if (!texture || this.tiles.get(key) !== loaded) return;
      texture.wrapS = THREE.ClampToEdgeWrapping;
      texture.wrapT = THREE.ClampToEdgeWrapping;
      texture.needsUpdate = true;
      material.map = texture;
      material.color.set(0xffffff);
      material.vertexColors = false;
      material.needsUpdate = true;
    });
  }

  private unload(key: string): void {
    const loaded = this.tiles.get(key);
    this.tiles.delete(key);
    this.options.onTileUnloaded?.(key);
    if (!loaded) return;
    this.options.group.remove(loaded.mesh);
    loaded.mesh.geometry.dispose();
    (loaded.mesh.material as THREE.Material).dispose();
    loaded.releaseTexture?.();
  }

  dispose(): void {
    this.disposed = true;
    for (const key of [...this.tiles.keys()]) this.unload(key);
  }
}

export async function loadDistantLand(worldspace: string, level: number, originX: number, originY: number): Promise<string> {
  const host = getCell();
  if (!host?.GetDistantLand) throw new Error('The cell host cannot read distant land');
  return host.GetDistantLand(worldspace, level, originX, originY);
}
