import * as THREE from 'three';
import { describe, expect, it, vi } from 'vitest';
import { createWorldStreamCache, startWorldStream } from './cellWorldStream';
import { markWorldTerrainChanged, TERRAIN_GRID } from './cellTerrain';
import type { CellTextureBinding } from './cellTextureHost';
import type { NeighbourSource } from './cellNeighbours';
import { renderHook } from '@testing-library/react';
import { useCellWorld } from './useCellWorld';

function textures(): CellTextureBinding {
  const scope = (): CellTextureBinding => ({
    requestMap: () => undefined,
    requestDecal: () => undefined,
    noteShape: () => undefined,
    terrain: { acquire: async () => null, release: () => undefined },
    scope,
    detached: scope,
    release: () => undefined,
  });
  return scope();
}

function base64(bytes: Uint8Array): string {
  let text = '';
  for (const byte of bytes) text += String.fromCharCode(byte);
  return btoa(text);
}

function world(gridX: number, gridY: number): string {
  const vertices = TERRAIN_GRID * TERRAIN_GRID;
  const heights = new Float32Array(vertices);
  return JSON.stringify({
    cells: [{ gridX, gridY, cellFormKey: '000001:Test.esm', heights: base64(new Uint8Array(heights.buffer)), colors: null, layers: [] }],
    malformedCells: 0,
  });
}

function groundOf(scene: THREE.Scene): number {
  return scene.getObjectByName('terrain')?.children.length ?? 0;
}

describe('startWorldStream', () => {
  it('reuses the ground read by an earlier viewer build until the land is edited', async () => {
    const cache = createWorldStreamCache();
    const loadTerrain = vi.fn(async (_world: string, x: number, y: number) => world(x, y));
    const build = () => {
      const scene = new THREE.Scene();
      const stream = startWorldStream(scene, {
        worldspace: '00003C:Fallout4.esm', origin: new THREE.Vector3(), cache, textures: textures(), loadTerrain,
        range: { objects: 1, distant: false }, skip: () => null,
      });
      stream.follow(new THREE.Vector3());
      return { scene, stream };
    };
    const first = build();
    await vi.waitFor(() => expect(groundOf(first.scene)).toBe(1));
    first.stream.dispose();
    const second = build();
    await vi.waitFor(() => expect(groundOf(second.scene)).toBe(1));
    second.stream.dispose();
    expect(loadTerrain).toHaveBeenCalledTimes(1);
    markWorldTerrainChanged();
    const third = build();
    await vi.waitFor(() => expect(groundOf(third.scene)).toBe(1));
    third.stream.dispose();
    expect(loadTerrain).toHaveBeenCalledTimes(2);
  });

  it('changes the ground and neighbour range and turns distant land off and on in place, then follows the camera again', async () => {
    const loadTerrain = vi.fn<(worldspace: string, x: number, y: number, radius: number) => Promise<string>>(
      async (_world, x, y) => world(x, y));
    const loadDistant = vi.fn(async (_world: string, level: number, x: number, y: number) =>
      JSON.stringify({ level, originX: x, originY: y, landCells: 0 }));
    const neighbours: NeighbourSource = { references: vi.fn(async () => []), geometry: vi.fn(async () => ({})) };
    const asked = () => new Set(vi.mocked(neighbours.references).mock.calls.map(([, x, y]) => `${x},${y}`));
    const scene = new THREE.Scene();
    const stream = startWorldStream(scene, {
      worldspace: '00003C:Fallout4.esm', origin: new THREE.Vector3(), cache: createWorldStreamCache(), textures: textures(),
      loadTerrain, loadDistant, neighbours, range: { objects: 1, distant: true }, skip: () => ({ x: 0, y: 0 }),
    });
    stream.follow(new THREE.Vector3());
    await vi.waitFor(() => expect(loadDistant).toHaveBeenCalled());
    await vi.waitFor(() => expect(asked().size).toBe(8));
    expect(asked().has('3,0')).toBe(false);
    expect(loadTerrain.mock.calls.map(call => call[3])).toEqual([2]);
    expect(scene.getObjectByName('distant land')).toBeDefined();
    stream.setRange(4, true);
    await vi.waitFor(() => expect(loadTerrain.mock.calls.map(call => call[3])).toEqual([2, 4]));
    await vi.waitFor(() => expect(asked().has('3,0') && asked().has('-4,0') && asked().has('0,4')).toBe(true));
    expect(scene.getObjectByName('distant land')).toBeDefined();
    stream.setRange(4, false);
    expect(scene.getObjectByName('distant land')).toBeUndefined();
    stream.setRange(4, true);
    expect(scene.getObjectByName('distant land')).toBeDefined();
    stream.dispose();
    expect(scene.getObjectByName('distant land')).toBeUndefined();
    expect(scene.getObjectByName('terrain')).toBeUndefined();
  });

  // Regression: each geometry publish during a cell load rebuilt the scene and threw the ground and neighbours away.
  it('keeps its ground and neighbours when the viewer moves it to a new scene, and starts neighbours once they are offered', async () => {
    const loadTerrain = vi.fn(async (_world: string, x: number, y: number) => world(x, y));
    const neighbours: NeighbourSource = { references: vi.fn(async () => []), geometry: vi.fn(async () => ({})) };
    const root = new THREE.Group();
    const first = new THREE.Scene();
    first.add(root);
    const stream = startWorldStream(root, {
      worldspace: '00003C:Fallout4.esm', origin: new THREE.Vector3(), cache: createWorldStreamCache(), textures: textures(),
      loadTerrain, range: { objects: 1, distant: false }, skip: () => ({ x: 0, y: 0 }),
    });
    stream.follow(new THREE.Vector3());
    await vi.waitFor(() => expect(groundOf(first)).toBe(1));
    expect(neighbours.references).not.toHaveBeenCalled();

    first.remove(root);
    const second = new THREE.Scene();
    second.add(root);
    stream.setCamera(new THREE.PerspectiveCamera());
    stream.setNeighbours(neighbours);
    await vi.waitFor(() => expect(neighbours.references).toHaveBeenCalledTimes(8));
    expect(groundOf(second)).toBe(1);
    expect(loadTerrain).toHaveBeenCalledTimes(1);
    stream.setNeighbours(neighbours);
    stream.setNeighbours(undefined);
    expect(neighbours.references).toHaveBeenCalledTimes(8);
    stream.dispose();
    expect(root.children).toHaveLength(0);
  });

  it('reports a neighbour cell that cannot be read', async () => {
    const onError = vi.fn();
    const neighbours: NeighbourSource = {
      references: vi.fn(async () => { throw new Error('bridge closed'); }),
      geometry: vi.fn(async () => ({})),
    };
    const stream = startWorldStream(new THREE.Scene(), {
      worldspace: '00003C:Fallout4.esm', origin: new THREE.Vector3(), cache: createWorldStreamCache(), textures: textures(),
      neighbours, range: { objects: 1, distant: false }, skip: () => ({ x: 0, y: 0 }), onError,
    });
    stream.follow(new THREE.Vector3());
    await vi.waitFor(() => expect(onError).toHaveBeenCalledTimes(8));
    expect(onError.mock.calls[0][0]).toEqual(new Error('bridge closed'));
    stream.dispose();
  });

  it('keeps distant object visibility keyed to object radius rather than clamped terrain radius', async () => {
    const loadTerrain = vi.fn(async (_world: string, x: number, y: number) => world(x, y));
    const loadDistant = vi.fn(async (_world: string, level: number, x: number, y: number) => JSON.stringify(
      x === 4 && y === 0
        ? {
          level,
          originX: x,
          originY: y,
          side: 17,
          landCells: 1,
          heights: base64(new Uint8Array(new Float32Array(17 * 17).buffer)),
          colors: base64(new Uint8Array(17 * 17 * 3)),
          texture: `Textures\\Terrain\\TestWorld\\TestWorld.${level}.${x}.${y}.DDS`,
        }
        : { level, originX: x, originY: y, landCells: 0 },
    ));
    const neighbours: NeighbourSource = {
      references: vi.fn(async () => []),
      geometry: vi.fn(async (paths: string[]) => Object.fromEntries(paths.map(path => [path, {
        fo4: true,
        shapes: [{ name: 'lod', verts: [0, 0, 0, 10, 0, 0, 0, 10, 0], tris: [0, 1, 2], normals: [], uvs: [] }],
      }]))),
    };
    const scene = new THREE.Scene();
    const stream = startWorldStream(scene, {
      worldspace: 'test-worldspace',
      origin: new THREE.Vector3(2 * 4096, 0, 0),
      cache: createWorldStreamCache(),
      textures: textures(),
      loadTerrain,
      loadDistant,
      neighbours,
      range: { objects: 1, distant: true },
      skip: () => ({ x: 2, y: 0 }),
    });
    stream.follow(new THREE.Vector3(0, 0, 0));
    await vi.waitFor(() => expect(scene.getObjectByName('distant objects 4,0')).toBeDefined());
    expect(scene.getObjectByName('distant objects 4,0')!.visible).toBe(true);
    stream.setRange(2, true);
    expect(scene.getObjectByName('distant objects 4,0')!.visible).toBe(false);
    stream.dispose();
  });
});

// Regression: the viewer tore down and rebuilt the ground, neighbours and distant land on every geometry batch of a cell load.
describe('useCellWorld', () => {
  it('keeps one world stream while the cell scene is rebuilt and starts a new one only for a new worldspace', async () => {
    const loadTerrain = vi.fn(async (_world: string, x: number, y: number) => world(x, y));
    let worldspace = '00003C:Fallout4.esm';
    const hook = renderHook(() => useCellWorld({
      worldspace, loadTerrain, enabled: true, range: () => ({ objects: 0, distant: false }), skip: () => null, onError: () => {},
    }));
    const build = () => {
      const scene = new THREE.Scene();
      const detach = hook.result.current.attach(scene, new THREE.Vector3(), new THREE.PerspectiveCamera(), textures());
      hook.result.current.stream()?.follow(new THREE.Vector3());
      return { scene, detach };
    };
    const first = build();
    const stream = hook.result.current.stream();
    await vi.waitFor(() => expect(groundOf(first.scene)).toBe(1));
    const ground = first.scene.getObjectByName('terrain')!.children[0];
    first.detach();
    const second = build();
    expect(hook.result.current.stream()).toBe(stream);
    expect(second.scene.getObjectByName('terrain')!.children[0]).toBe(ground);
    expect(first.scene.children).toHaveLength(0);

    worldspace = '0A0001:Other.esm';
    hook.rerender();
    expect(hook.result.current.stream()).not.toBe(stream);
    hook.result.current.stream()?.follow(new THREE.Vector3());
    await vi.waitFor(() => expect(loadTerrain).toHaveBeenCalledTimes(2));
    expect(loadTerrain.mock.calls[1][0]).toBe('0A0001:Other.esm');
    second.detach();
    hook.unmount();
    expect(second.scene.children).toHaveLength(0);
  });
});
