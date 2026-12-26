import * as THREE from 'three';
import { getCell } from '../../../core/backend';

export const TERRAIN_CELL_UNITS = 4096;
export const TERRAIN_GRID = 33;
export const TERRAIN_VERTEX_SPACING = TERRAIN_CELL_UNITS / (TERRAIN_GRID - 1);
export const TERRAIN_LAYERS = 4;
export const TERRAIN_TEXTURE_REPEAT_UNITS = 512;
export const TERRAIN_FALLBACK_COLOR = 0x6f6450;
export const TERRAIN_DEFAULT_RADIUS = 2;
export const TERRAIN_RETRY_MS = 5000;

export type TerrainLayer = { diffuse: string; weights: Uint8Array };

export type TerrainCell = {
  gridX: number;
  gridY: number;
  cellFormKey: string;
  heights: Float32Array;
  colors: Uint8Array | null;
  layers: TerrainLayer[];
};

export type WorldTerrain = { cells: TerrainCell[]; malformedCells: number };

type RawLayer = { diffuse: string; weights: string };
type RawCell = { gridX: number; gridY: number; cellFormKey: string; heights: string; colors: string | null; layers: RawLayer[] };

function decodeBase64(text: string): Uint8Array {
  const binary = atob(text);
  const bytes = new Uint8Array(binary.length);
  for (let i = 0; i < binary.length; i++) bytes[i] = binary.charCodeAt(i);
  return bytes;
}

const vertexCount = TERRAIN_GRID * TERRAIN_GRID;

export function parseWorldTerrain(json: string): WorldTerrain {
  const raw = JSON.parse(json) as { cells?: RawCell[]; malformedCells?: number };
  const cells: TerrainCell[] = [];
  for (const cell of raw.cells ?? []) {
    const heightBytes = decodeBase64(cell.heights);
    if (heightBytes.length !== vertexCount * 4) continue;
    const colors = cell.colors ? decodeBase64(cell.colors) : null;
    cells.push({
      gridX: cell.gridX,
      gridY: cell.gridY,
      cellFormKey: cell.cellFormKey,
      heights: new Float32Array(heightBytes.buffer),
      colors: colors && colors.length === vertexCount * 3 ? colors : null,
      layers: cell.layers
        .map(layer => ({ diffuse: layer.diffuse, weights: decodeBase64(layer.weights) }))
        .filter(layer => layer.weights.length === vertexCount)
        .slice(0, TERRAIN_LAYERS),
    });
  }
  return { cells, malformedCells: raw.malformedCells ?? 0 };
}

export function terrainCellKey(gridX: number, gridY: number): string {
  return `${gridX},${gridY}`;
}

export function buildTerrainGeometry(cell: TerrainCell, origin: THREE.Vector3): THREE.BufferGeometry {
  const positions = new Float32Array(vertexCount * 3);
  const uvs = new Float32Array(vertexCount * 2);
  const weights = new Uint8Array(vertexCount * TERRAIN_LAYERS);
  const baseX = cell.gridX * TERRAIN_CELL_UNITS;
  const baseY = cell.gridY * TERRAIN_CELL_UNITS;
  for (let row = 0; row < TERRAIN_GRID; row++) {
    for (let col = 0; col < TERRAIN_GRID; col++) {
      const v = row * TERRAIN_GRID + col;
      const x = baseX + col * TERRAIN_VERTEX_SPACING;
      const y = baseY + row * TERRAIN_VERTEX_SPACING;
      positions[v * 3] = x - origin.x;
      positions[v * 3 + 1] = y - origin.y;
      positions[v * 3 + 2] = cell.heights[v] - origin.z;
      uvs[v * 2] = x / TERRAIN_TEXTURE_REPEAT_UNITS;
      uvs[v * 2 + 1] = y / TERRAIN_TEXTURE_REPEAT_UNITS;
      cell.layers.forEach((layer, i) => { weights[v * TERRAIN_LAYERS + i] = layer.weights[v]; });
    }
  }
  const index = new Uint16Array((TERRAIN_GRID - 1) * (TERRAIN_GRID - 1) * 6);
  let n = 0;
  for (let row = 0; row < TERRAIN_GRID - 1; row++) {
    for (let col = 0; col < TERRAIN_GRID - 1; col++) {
      const a = row * TERRAIN_GRID + col;
      const b = a + 1;
      const c = a + TERRAIN_GRID;
      const d = c + 1;
      index.set([a, b, d, a, d, c], n);
      n += 6;
    }
  }
  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute('position', new THREE.BufferAttribute(positions, 3));
  geometry.setAttribute('terrainUv', new THREE.BufferAttribute(uvs, 2));
  geometry.setAttribute('terrainWeights', new THREE.BufferAttribute(weights, TERRAIN_LAYERS, true));
  if (cell.colors) geometry.setAttribute('color', new THREE.BufferAttribute(cell.colors, 3, true));
  geometry.setIndex(new THREE.BufferAttribute(index, 1));
  geometry.computeVertexNormals();
  geometry.computeBoundingSphere();
  return geometry;
}

const TERRAIN_VERTEX_HEAD = `#include <common>
attribute vec4 terrainWeights;
attribute vec2 terrainUv;
varying vec4 vTerrainWeights;
varying vec2 vTerrainUv;`;

const TERRAIN_FRAGMENT_HEAD = `#include <common>
uniform sampler2D terrainMap0;
uniform sampler2D terrainMap1;
uniform sampler2D terrainMap2;
uniform sampler2D terrainMap3;
uniform vec4 terrainHasMap;
uniform vec3 terrainFallback;
varying vec4 vTerrainWeights;
varying vec2 vTerrainUv;`;

const TERRAIN_BLEND = `vec4 terrainW = vTerrainWeights * terrainHasMap;
float terrainSum = terrainW.x + terrainW.y + terrainW.z + terrainW.w;
vec3 terrainColor = terrainFallback;
if (terrainSum > 0.001) {
  vec3 blended = (texture2D(terrainMap0, vTerrainUv).rgb * terrainW.x + texture2D(terrainMap1, vTerrainUv).rgb * terrainW.y
    + texture2D(terrainMap2, vTerrainUv).rgb * terrainW.z + texture2D(terrainMap3, vTerrainUv).rgb * terrainW.w) / terrainSum;
  terrainColor = mix(terrainFallback, blended, clamp(terrainSum, 0.0, 1.0));
}
diffuseColor.rgb *= terrainColor;`;

export type TerrainMaterial = THREE.MeshStandardMaterial & {
  terrainUniforms: {
    terrainMap0: { value: THREE.Texture | null };
    terrainMap1: { value: THREE.Texture | null };
    terrainMap2: { value: THREE.Texture | null };
    terrainMap3: { value: THREE.Texture | null };
    terrainHasMap: { value: THREE.Vector4 };
    terrainFallback: { value: THREE.Color };
  };
  setLayerTexture: (layer: number, texture: THREE.Texture) => void;
};

export function makeTerrainMaterial(hasVertexColors: boolean): TerrainMaterial {
  const material = new THREE.MeshStandardMaterial({ roughness: 0.95, metalness: 0, vertexColors: hasVertexColors }) as TerrainMaterial;
  const uniforms: TerrainMaterial['terrainUniforms'] = {
    terrainMap0: { value: null },
    terrainMap1: { value: null },
    terrainMap2: { value: null },
    terrainMap3: { value: null },
    terrainHasMap: { value: new THREE.Vector4(0, 0, 0, 0) },
    terrainFallback: { value: new THREE.Color(TERRAIN_FALLBACK_COLOR) },
  };
  material.terrainUniforms = uniforms;
  material.setLayerTexture = (layer, texture) => {
    if (layer < 0 || layer >= TERRAIN_LAYERS) return;
    uniforms[`terrainMap${layer}` as 'terrainMap0'].value = texture;
    uniforms.terrainHasMap.value.setComponent(layer, 1);
  };
  material.onBeforeCompile = shader => {
    Object.assign(shader.uniforms, uniforms);
    shader.vertexShader = shader.vertexShader
      .replace('#include <common>', TERRAIN_VERTEX_HEAD)
      .replace('#include <begin_vertex>', '#include <begin_vertex>\nvTerrainWeights = terrainWeights;\nvTerrainUv = terrainUv;');
    shader.fragmentShader = shader.fragmentShader
      .replace('#include <common>', TERRAIN_FRAGMENT_HEAD)
      .replace('#include <map_fragment>', TERRAIN_BLEND);
  };
  material.customProgramCacheKey = () => 'cell-terrain';
  return material;
}

export type TerrainTextures = {
  acquire: (path: string) => Promise<THREE.Texture | null>;
  acquireLease?: (path: string) => { promise: Promise<THREE.Texture | null>; release: () => void };
  release: (path: string) => void;
};

type LoadedCell = { mesh: THREE.Mesh; releases: (() => void)[] };

export type TerrainStreamerOptions = {
  group: THREE.Group;
  origin: THREE.Vector3;
  radius: number;
  fetchTerrain: (gridX: number, gridY: number, radius: number) => Promise<string>;
  textures: TerrainTextures;
  onError?: (error: unknown) => void;
  onMalformed?: (count: number, gridX: number, gridY: number) => void;
};

export function gridOfPosition(x: number, y: number, origin: THREE.Vector3): { x: number; y: number } {
  return {
    x: Math.floor((x + origin.x) / TERRAIN_CELL_UNITS),
    y: Math.floor((y + origin.y) / TERRAIN_CELL_UNITS),
  };
}

export class TerrainStreamer {
  private readonly cells = new Map<string, LoadedCell>();
  private focusKey: string | null = null;
  private center = { x: 0, y: 0 };
  private generation = 0;
  private narrowedAt = 0;
  private failedAt: number | null = null;
  private disposed = false;
  private readonly options: TerrainStreamerOptions;

  constructor(options: TerrainStreamerOptions) {
    this.options = options;
  }

  get loadedKeys(): string[] {
    return [...this.cells.keys()];
  }

  private within(gridX: number, gridY: number, reach: number): boolean {
    return Math.abs(gridX - this.center.x) <= reach && Math.abs(gridY - this.center.y) <= reach;
  }

  async focus(gridX: number, gridY: number): Promise<void> {
    const key = terrainCellKey(gridX, gridY);
    if (this.disposed) return;
    if (key === this.focusKey && (this.failedAt === null || Date.now() - this.failedAt < TERRAIN_RETRY_MS)) return;
    this.focusKey = key;
    this.failedAt = null;
    this.center = { x: gridX, y: gridY };
    const generation = ++this.generation;
    for (const [cellKey, loaded] of this.cells) {
      const [x, y] = cellKey.split(',').map(Number);
      if (!this.within(x, y, this.options.radius + 1)) this.unload(cellKey, loaded);
    }
    let terrain: WorldTerrain;
    try {
      terrain = parseWorldTerrain(await this.options.fetchTerrain(gridX, gridY, this.options.radius));
    } catch (error) {
      if (this.focusKey === key) this.failedAt = Date.now();
      this.options.onError?.(error);
      return;
    }
    if (this.disposed) return;
    if (terrain.malformedCells > 0) this.options.onMalformed?.(terrain.malformedCells, gridX, gridY);
    for (const cell of terrain.cells) {
      const cellKey = terrainCellKey(cell.gridX, cell.gridY);
      const exact = generation === this.generation || generation <= this.narrowedAt;
      const keep = exact ? this.options.radius : this.options.radius + 1;
      if (this.cells.has(cellKey) || !this.within(cell.gridX, cell.gridY, keep)) continue;
      this.load(cellKey, cell);
    }
  }

  setRadius(radius: number): void {
    if (radius === this.options.radius) return;
    const narrower = radius < this.options.radius;
    this.options.radius = radius;
    this.focusKey = null;
    if (!narrower) return;
    this.narrowedAt = this.generation;
    for (const [cellKey, loaded] of this.cells) {
      const [x, y] = cellKey.split(',').map(Number);
      if (!this.within(x, y, radius)) this.unload(cellKey, loaded);
    }
  }

  private load(cellKey: string, cell: TerrainCell): void {
    const material = makeTerrainMaterial(cell.colors !== null);
    const mesh = new THREE.Mesh(buildTerrainGeometry(cell, this.options.origin), material);
    mesh.name = `terrain ${cellKey}`;
    mesh.userData.terrainCell = cell.cellFormKey;
    mesh.receiveShadow = true;
    const loaded: LoadedCell = { mesh, releases: [] };
    this.cells.set(cellKey, loaded);
    this.options.group.add(mesh);
    cell.layers.forEach((layer, index) => {
      const lease = this.options.textures.acquireLease?.(layer.diffuse);
      const promise = lease ? lease.promise : this.options.textures.acquire(layer.diffuse);
      loaded.releases.push(lease ? lease.release : () => this.options.textures.release(layer.diffuse));
      void promise.then(texture => {
        if (texture && this.cells.get(cellKey) === loaded) material.setLayerTexture(index, texture);
      });
    });
  }

  private unload(cellKey: string, loaded: LoadedCell): void {
    this.cells.delete(cellKey);
    this.options.group.remove(loaded.mesh);
    loaded.mesh.geometry.dispose();
    (loaded.mesh.material as THREE.Material).dispose();
    for (const release of loaded.releases) release();
  }

  dispose(): void {
    this.disposed = true;
    for (const [cellKey, loaded] of [...this.cells]) this.unload(cellKey, loaded);
  }
}

export type CellTerrainView = {
  follow: (target: THREE.Vector3) => void;
  setRadius: (radius: number) => void;
  dispose: () => void;
};

export function createCellTerrain(
  scene: THREE.Object3D,
  origin: THREE.Vector3,
  fetchTerrain: TerrainStreamerOptions['fetchTerrain'],
  textures: TerrainTextures,
  radius = TERRAIN_DEFAULT_RADIUS,
): CellTerrainView {
  const group = new THREE.Group();
  group.name = 'terrain';
  scene.add(group);
  const streamer = new TerrainStreamer({
    group, origin, radius, fetchTerrain, textures,
    onError: error => console.warn('Cell terrain: the ground around the camera could not be read:', error),
    onMalformed: (count, x, y) => console.warn(`Cell terrain: ${count} LAND record(s) around grid ${x},${y} could not be read`),
  });
  return {
    follow: target => {
      const grid = gridOfPosition(target.x, target.y, origin);
      void streamer.focus(grid.x, grid.y);
    },
    setRadius: next => streamer.setRadius(next),
    dispose: () => {
      streamer.dispose();
      scene.remove(group);
    },
  };
}

let terrainVersion = 0;

export function worldTerrainVersion(): number {
  return terrainVersion;
}

export function markWorldTerrainChanged(): void {
  terrainVersion += 1;
}

export async function loadWorldTerrain(worldspace: string, gridX: number, gridY: number, radius: number): Promise<string> {
  const host = getCell();
  if (!host?.GetWorldTerrain) throw new Error('The cell host cannot read world terrain');
  return host.GetWorldTerrain(worldspace, gridX, gridY, radius, TERRAIN_LAYERS);
}
