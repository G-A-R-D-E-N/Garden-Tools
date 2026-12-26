import * as THREE from 'three';
import { NeighbourStore, NeighbourStreamer, type NeighbourHit, type NeighbourSource } from './cellNeighbours';
import type { CellTextureBinding } from './cellTextureHost';
import { createCellTerrain, gridOfPosition, TERRAIN_DEFAULT_RADIUS, worldTerrainVersion, type CellTerrainView } from './cellTerrain';
import { DISTANT_DEFAULT_RADIUS, DistantLandStreamer } from './cellDistantLand';
import { DistantObjectStreamer } from './cellDistantObjects';

export const WORLD_TERRAIN_RESPONSES_KEPT = 8;
export const WORLD_DISTANT_TILES_KEPT = 128;

export type WorldStreamCache = {
  neighbours: NeighbourStore;
  terrain: Map<string, Promise<string>>;
  distant: Map<string, Promise<string>>;
};

export function createWorldStreamCache(): WorldStreamCache {
  return { neighbours: new NeighbourStore(), terrain: new Map(), distant: new Map() };
}

export type WorldStreamOptions = {
  worldspace: string;
  origin: THREE.Vector3;
  cache: WorldStreamCache;
  textures: CellTextureBinding;
  loadTerrain?: (worldspace: string, gridX: number, gridY: number, radius: number) => Promise<string>;
  loadDistant?: (worldspace: string, level: number, originX: number, originY: number) => Promise<string>;
  neighbours?: NeighbourSource;
  camera?: THREE.Camera;
  range: WorldRange;
  skip: () => { x: number; y: number } | null | undefined;
  effectsVisible?: () => boolean;
  onError?: (error: unknown) => void;
};

export type WorldRange = { objects: number; distant: boolean };

export type WorldStream = {
  follow: (target: THREE.Vector3) => void;
  setRange: (objects: number, distant: boolean) => void;
  setCamera: (camera: THREE.Camera | undefined) => void;
  setNeighbours: (source: NeighbourSource | undefined) => void;
  pickNeighbour: (raycaster: THREE.Raycaster) => NeighbourHit | null;
  dispose: () => void;
};

export const terrainRadiusFor = (objects: number): number => Math.max(TERRAIN_DEFAULT_RADIUS, objects);

function remember(store: Map<string, Promise<string>>, kept: number, key: string, load: () => Promise<string>): Promise<string> {
  const hit = store.get(key);
  if (hit) return hit;
  const pending = load();
  store.set(key, pending);
  while (store.size > kept) store.delete(store.keys().next().value as string);
  pending.catch(() => {
    if (store.get(key) === pending) store.delete(key);
  });
  return pending;
}

function cachedTerrain(options: WorldStreamOptions, load: NonNullable<WorldStreamOptions['loadTerrain']>) {
  const { cache, worldspace } = options;
  return (gridX: number, gridY: number, radius: number): Promise<string> => remember(
    cache.terrain, WORLD_TERRAIN_RESPONSES_KEPT, `${worldspace}|${worldTerrainVersion()}|${gridX}|${gridY}|${radius}`,
    () => load(worldspace, gridX, gridY, radius));
}

function startDistantLand(
  scene: THREE.Object3D,
  options: WorldStreamOptions,
  load: NonNullable<WorldStreamOptions['loadDistant']>,
  terrainNearRadius: number,
  objectNearRadius: number,
  loadGeometry?: NeighbourSource['geometry'],
) {
  const { cache, worldspace } = options;
  const group = new THREE.Group();
  group.name = 'distant land';
  scene.add(group);
  const objects = new DistantObjectStreamer({
    group,
    origin: options.origin,
    nearRadius: objectNearRadius,
    loadGeometry,
    textures: () => options.textures.scope(),
  });
  const streamer = new DistantLandStreamer({
    group,
    origin: options.origin,
    radius: DISTANT_DEFAULT_RADIUS,
    nearRadius: terrainNearRadius,
    fetchTile: (level, x, y) => remember(
      cache.distant, WORLD_DISTANT_TILES_KEPT, `${worldspace}|${worldTerrainVersion()}|${level}|${x}|${y}`,
      () => load(worldspace, level, x, y)),
    textures: options.textures.terrain,
    onTileLoaded: tile => objects.enqueueTile(tile),
    onTileUnloaded: key => objects.unloadTile(key),
    onError: error => console.warn('Cell distant land: a tile could not be read:', error),
    onMalformed: (count, x, y) => console.warn(`Cell distant land: ${count} LAND record(s) in the tile at ${x},${y} could not be read`),
  });
  return {
    focus: (x: number, y: number) => {
      objects.focus(x, y);
      void streamer.focus(x, y);
    },
    setNearRadius: (terrainRadius: number, objectRadius: number) => {
      objects.setNearRadius(objectRadius);
      streamer.setNearRadius(terrainRadius);
    },
    setLoadGeometry: (next: NeighbourSource['geometry'] | undefined) => objects.setLoadGeometry(next),
    dispose: () => {
      objects.dispose();
      streamer.dispose();
      scene.remove(group);
    },
  };
}

// scene may be a group the caller moves between viewer scenes, so the ground and neighbours outlive a scene rebuild.
export function startWorldStream(scene: THREE.Object3D, options: WorldStreamOptions): WorldStream {
  let range = options.range;
  let camera = options.camera;
  let last: THREE.Vector3 | null = null;
  const terrainNearRadius = () => options.loadTerrain ? terrainRadiusFor(range.objects) : -1;
  const objectNearRadius = () => range.objects;
  const terrain: CellTerrainView | null = options.loadTerrain
    ? createCellTerrain(scene, options.origin, cachedTerrain(options, options.loadTerrain), options.textures.terrain,
      terrainRadiusFor(range.objects))
    : null;
  let neighbourSource = options.neighbours;
  const startDistant = () => options.loadDistant && range.distant
    ? startDistantLand(scene, options, options.loadDistant, terrainNearRadius(), objectNearRadius(), neighbourSource?.geometry)
    : null;
  let distant = startDistant();
  const startNeighbours = (source: NeighbourSource | undefined) => source
    ? new NeighbourStreamer({
      scene,
      origin: options.origin,
      radius: range.objects,
      worldspace: options.worldspace,
      store: options.cache.neighbours,
      source,
      skip: options.skip,
      camera,
      effectsVisible: options.effectsVisible,
      textures: () => options.textures.scope(),
      onError: options.onError,
    })
    : null;
  let neighbours = startNeighbours(neighbourSource);
  const follow = (target: THREE.Vector3) => {
    (last ??= new THREE.Vector3()).copy(target);
    terrain?.follow(target);
    if (!neighbours && !distant) return;
    const grid = gridOfPosition(target.x, target.y, options.origin);
    distant?.focus(grid.x, grid.y);
    if (!neighbours) return;
    void neighbours.focus(grid.x, grid.y);
    neighbours.updateBillboards();
  };
  return {
    follow,
    setRange: (objects, showDistant) => {
      if (objects === range.objects && showDistant === range.distant) return;
      range = { objects, distant: showDistant };
      terrain?.setRadius(terrainRadiusFor(objects));
      if (neighbours) void neighbours.setRadius(objects);
      if (distant && !showDistant) {
        distant.dispose();
        distant = null;
      } else if (!distant) {
        distant = startDistant();
      }
      distant?.setNearRadius(terrainNearRadius(), objectNearRadius());
      if (last) follow(last);
    },
    setCamera: next => {
      camera = next;
      neighbours?.setCamera(next);
    },
    setNeighbours: source => {
      if (source === neighbourSource) return;
      neighbourSource = source;
      neighbours?.dispose();
      neighbours = startNeighbours(source);
      distant?.setLoadGeometry(source?.geometry);
      if (last) follow(last);
    },
    pickNeighbour: raycaster => neighbours?.pick(raycaster) ?? null,
    dispose: () => {
      distant?.dispose();
      neighbours?.dispose();
      terrain?.dispose();
    },
  };
}
