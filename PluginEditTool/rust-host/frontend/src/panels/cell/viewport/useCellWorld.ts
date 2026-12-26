import { useCallback, useEffect, useLayoutEffect, useMemo, useRef } from 'react';
import * as THREE from 'three';
import type { CellGeoMap } from './cellGeometry';
import type { NeighbourSource } from './cellNeighbours';
import type { CellTextureBinding } from './cellTextureHost';
import { createWorldStreamCache, startWorldStream, type WorldRange, type WorldStream } from './cellWorldStream';
import { loadDistantLand } from './cellDistantLand';

type CellWorldOptions = {
  worldspace?: string | null;
  loadTerrain?: (worldspace: string, gridX: number, gridY: number, radius: number) => Promise<string>;
  loadNeighbours?: NeighbourSource;
  geometry?: CellGeoMap;
  enabled: boolean;
  range: () => WorldRange;
  skip: () => { x: number; y: number } | null | undefined;
  effectsVisible?: () => boolean;
  onError: (error: unknown) => void;
};

type SceneSlot = { origin: THREE.Vector3; camera: THREE.Camera; textures: CellTextureBinding };

// The ground, neighbour cells and distant land around the viewed cell, kept alive while the cell's own scene is rebuilt.
export function useCellWorld(options: CellWorldOptions) {
  const cache = useRef(createWorldStreamCache());
  const root = useRef<THREE.Group | null>(null);
  const slot = useRef<SceneSlot | null>(null);
  const held = useRef<{ key: string; stream: WorldStream; textures: CellTextureBinding } | null>(null);
  const opts = useRef(options);
  useLayoutEffect(() => { opts.current = options; });

  const drop = useCallback(() => {
    const was = held.current;
    held.current = null;
    was?.stream.dispose();
    was?.textures.release();
  }, []);

  const sync = useCallback(() => {
    const current = slot.current;
    const group = root.current;
    if (!current || !group) return;
    const { worldspace, loadTerrain, loadNeighbours, enabled } = opts.current;
    const key = worldspace && enabled ? `${worldspace}|${current.origin.toArray().join(',')}|${loadTerrain ? 'land' : ''}` : null;
    if (held.current && held.current.key !== key) drop();
    if (!key || !worldspace) return;
    if (!held.current) {
      const textures = current.textures.detached();
      const stream = startWorldStream(group, {
        worldspace, origin: current.origin.clone(), cache: cache.current, textures, loadTerrain,
        neighbours: loadNeighbours, loadDistant: loadTerrain ? loadDistantLand : undefined, camera: current.camera,
        range: opts.current.range(), skip: () => opts.current.skip(), onError: error => opts.current.onError(error),
        effectsVisible: () => opts.current.effectsVisible?.() ?? false,
      });
      held.current = { key, stream, textures };
    }
    held.current.stream.setCamera(current.camera);
    held.current.stream.setNeighbours(loadNeighbours);
  }, [drop]);

  useEffect(() => {
    if (options.worldspace && options.geometry) {
      cache.current.neighbours.seed(options.worldspace, options.geometry);
    }
  }, [options.worldspace, options.geometry]);
  useEffect(() => { sync(); }, [sync, options.worldspace, options.loadTerrain, options.loadNeighbours, options.enabled]);
  useEffect(() => drop, [drop]);

  const attach = useCallback((scene: THREE.Scene, origin: THREE.Vector3, camera: THREE.Camera, textures: CellTextureBinding) => {
    const group = root.current ??= Object.assign(new THREE.Group(), { name: 'world stream' });
    scene.add(group);
    slot.current = { origin: origin.clone(), camera, textures };
    sync();
    return () => {
      scene.remove(group);
      held.current?.stream.setCamera(undefined);
      slot.current = null;
    };
  }, [sync]);

  return useMemo(() => ({ attach, stream: () => held.current?.stream }), [attach]);
}
