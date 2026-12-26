import * as THREE from 'three';
import { describe, expect, it, vi } from 'vitest';
import type { CellPlacedReference } from '../../../core/backend';
import type { CellGeoMap } from './cellGeometry';
import {
  createNeighbourSource, NEIGHBOUR_GEOMETRY_CHUNK, NeighbourStore, NeighbourStreamer, type NeighbourSource,
} from './cellNeighbours';
import type { CellTextureBinding } from './cellTextureHost';

function reference(gridX: number, gridY: number, index: number): CellPlacedReference {
  return {
    formKey: `${gridX}${gridY}${index}:Test.esm`,
    recordType: 'REFR',
    baseFormKey: '000800:Test.esm',
    modelPath: `meshes\\cell${gridX}_${gridY}_${index}.nif`,
    position: { x: gridX * 4096 + 100, y: gridY * 4096 + 100, z: 0 },
    rotation: { x: 0, y: 0, z: 0 },
    scale: 1,
  };
}

function triangle(): CellGeoMap[string] {
  return { fo4: true, shapes: [{ name: 'shape', verts: [0, 0, 0, 10, 0, 0, 0, 10, 0], tris: [0, 1, 2], normals: [], uvs: [] }] };
}

function fakeSource(perCell = 2) {
  const references = vi.fn(async (_world: string, gridX: number, gridY: number) =>
    Array.from({ length: perCell }, (_, index) => reference(gridX, gridY, index)));
  const geometry = vi.fn(async (paths: string[]) => Object.fromEntries(paths.map(path => [path, triangle()])) as CellGeoMap);
  return { references, geometry } satisfies NeighbourSource;
}

function fakeTextures() {
  const released = vi.fn();
  const scope = (): CellTextureBinding => ({
    requestMap: () => undefined,
    requestDecal: () => undefined,
    noteShape: () => undefined,
    terrain: { acquire: async () => null, release: () => undefined },
    scope,
    detached: scope,
    release: released,
  });
  return { scope, released };
}

function streamer(skip: { x: number; y: number } | null = { x: 0, y: 0 }, onError?: (error: unknown) => void) {
  const scene = new THREE.Scene();
  const source = fakeSource();
  const textures = fakeTextures();
  const neighbours = new NeighbourStreamer({
    scene, origin: new THREE.Vector3(), radius: 1, worldspace: '00003C:Fallout4.esm', store: new NeighbourStore(), source,
    skip: () => skip, textures: textures.scope, onError,
  });
  return { scene, source, textures, neighbours };
}

describe('createNeighbourSource', () => {
  it('reads the placed references of a grid cell and refuses a reply that carries an error', async () => {
    const host = {
      GetPlacedReferencesAtGrid: vi.fn(async () => JSON.stringify({ references: [reference(1, 2, 0)] })),
      GetGeometryBatch: vi.fn(async () => JSON.stringify({ error: 'No archive index' })),
    };
    const source = createNeighbourSource(() => host);
    expect(await source.references('00003C:Fallout4.esm', 1, 2)).toHaveLength(1);
    expect(host.GetPlacedReferencesAtGrid).toHaveBeenCalledWith('00003C:Fallout4.esm', 1, 2);
    await expect(source.geometry(['meshes\\a.nif'])).rejects.toThrow('No archive index');
    await expect(createNeighbourSource(() => undefined).references('w', 0, 0)).rejects.toThrow('not connected');
  });
});

describe('NeighbourStore', () => {
  it('asks for each cell and each model once, in chunks, and keeps them for the next viewer build', async () => {
    const source = fakeSource(NEIGHBOUR_GEOMETRY_CHUNK + 2);
    const store = new NeighbourStore();
    const first = await store.cell(source, 'world', 3, 4);
    const second = await store.cell(source, 'world', 3, 4);
    expect(first.references).toHaveLength(NEIGHBOUR_GEOMETRY_CHUNK + 2);
    expect(Object.keys(second.geometry)).toHaveLength(NEIGHBOUR_GEOMETRY_CHUNK + 2);
    expect(source.references).toHaveBeenCalledTimes(1);
    expect(source.geometry).toHaveBeenCalledTimes(2);
    await store.cell(source, 'another world', 3, 4);
    expect(source.references).toHaveBeenCalledTimes(2);
  });

  it('asks again for a cell whose references failed to load', async () => {
    const source = fakeSource();
    source.references.mockRejectedValueOnce(new Error('bridge closed'));
    const store = new NeighbourStore();
    await expect(store.cell(source, 'world', 0, 0)).rejects.toThrow('bridge closed');
    expect((await store.cell(source, 'world', 0, 0)).references).toHaveLength(2);
  });

  it('reuses seeded active-cell models without fetching them again and ignores error entries', async () => {
    const source = fakeSource(2);
    const store = new NeighbourStore();
    const seeded = reference(1, 0, 0).modelPath!;
    const errored = reference(1, 0, 1).modelPath!;
    store.seed('world', { [seeded]: triangle(), [errored]: { error: 'missing' } });
    const loaded = await store.cell(source, 'world', 1, 0);
    expect(source.geometry).toHaveBeenCalledTimes(1);
    expect(source.geometry).toHaveBeenCalledWith([errored]);
    expect(Object.keys(loaded.geometry)).toEqual([seeded, errored]);
  });

  it('keeps resolved models in the returned geometry map even when the shared cache evicts earlier chunks', async () => {
    const total = 1520;
    const source = fakeSource(total);
    const store = new NeighbourStore();
    const loaded = await store.cell(source, 'world', 0, 0);
    expect(Object.keys(loaded.geometry)).toHaveLength(total);
    expect(loaded.geometry[reference(0, 0, 0).modelPath!]).toBeDefined();
    expect(loaded.geometry[reference(0, 0, total - 1).modelPath!]).toBeDefined();
  });
});

describe('NeighbourStreamer', () => {
  it('loads the eight cells around the loaded cell, nearest first, with frustum culling on', async () => {
    const { scene, source, neighbours } = streamer();
    await neighbours.focus(0, 0);
    expect(neighbours.loadedKeys).toHaveLength(8);
    expect(neighbours.loadedKeys).not.toContain('0,0');
    expect(source.references.mock.calls.slice(0, 4).map(call => Math.abs(call[1]) + Math.abs(call[2]))).toEqual([1, 1, 1, 1]);
    const meshes: THREE.InstancedMesh[] = [];
    scene.traverse(object => { if (object instanceof THREE.InstancedMesh) meshes.push(object); });
    expect(meshes).toHaveLength(16);
    expect(meshes.every(mesh => mesh.frustumCulled && mesh.boundingSphere !== null)).toBe(true);
  });

  it('drops cells more than one ring beyond the radius as the camera moves and releases their textures', async () => {
    const { scene, neighbours, textures } = streamer();
    await neighbours.focus(0, 0);
    await neighbours.focus(3, 0);
    expect(neighbours.loadedKeys.every(key => Number(key.split(',')[0]) >= 1)).toBe(true);
    expect(textures.released).toHaveBeenCalledTimes(5);
    expect(neighbours.loadedKeys).toHaveLength(12);
    neighbours.dispose();
    expect(scene.children).toHaveLength(0);
    expect(textures.released).toHaveBeenCalledTimes(17);
  });

  it('loads a wider ring when the range grows and drops the cells outside it when the range shrinks', async () => {
    const { neighbours, textures } = streamer();
    await neighbours.focus(0, 0);
    await neighbours.setRadius(2);
    expect(neighbours.loadedKeys).toHaveLength(24);
    await neighbours.setRadius(0);
    expect(neighbours.loadedKeys).toEqual([]);
    expect(textures.released).toHaveBeenCalledTimes(24);
  });

  // Regression: a neighbour cell arriving after the lights were applied drew its mist with Effects unticked.
  it('loads a neighbour cell with blended effects hidden unless Effects is ticked', async () => {
    for (const ticked of [false, true]) {
      const scene = new THREE.Scene();
      const source = fakeSource(1);
      source.geometry.mockImplementation(async (paths: string[]) => Object.fromEntries(paths.map(path => [path, {
        fo4: true,
        shapes: [{ name: 'mist', verts: [0, 0, 0, 10, 0, 0, 0, 10, 0], tris: [0, 1, 2], normals: [], uvs: [], effectShader: true }],
      }])) as CellGeoMap);
      const neighbours = new NeighbourStreamer({
        scene, origin: new THREE.Vector3(), radius: 1, worldspace: 'world', store: new NeighbourStore(), source,
        skip: () => ({ x: 0, y: 0 }), textures: fakeTextures().scope, effectsVisible: () => ticked,
      });
      await neighbours.focus(0, 0);
      const meshes = scene.getObjectsByProperty('isInstancedMesh', true) as THREE.InstancedMesh[];
      expect(meshes).toHaveLength(8);
      expect(meshes.every(mesh => (mesh.material as THREE.Material).visible === ticked)).toBe(true);
    }
  });

  it('turns the billboards of the cells around to face the camera', async () => {
    const scene = new THREE.Scene();
    const camera = new THREE.PerspectiveCamera();
    const source = fakeSource(1);
    source.geometry.mockImplementation(async (paths: string[]) => Object.fromEntries(paths.map(path => [path, {
      fo4: true,
      shapes: [{ name: 'leaf', verts: [0, 0, 0, 10, 0, 0, 0, 10, 0], tris: [0, 1, 2], normals: [], uvs: [], billboard: true }],
    }])) as CellGeoMap);
    const neighbours = new NeighbourStreamer({
      scene, origin: new THREE.Vector3(), radius: 1, worldspace: 'world', store: new NeighbourStore(), source,
      skip: () => ({ x: 0, y: 0 }), textures: fakeTextures().scope, camera,
    });
    await neighbours.focus(0, 0);
    const mesh = scene.getObjectsByProperty('isInstancedMesh', true)[0] as THREE.InstancedMesh;
    const before = new THREE.Matrix4();
    const after = new THREE.Matrix4();
    neighbours.updateBillboards();
    mesh.getMatrixAt(0, before);
    camera.rotation.set(0, 0, 1);
    camera.updateMatrixWorld();
    neighbours.updateBillboards();
    mesh.getMatrixAt(0, after);
    expect(after.equals(before)).toBe(false);
  });

  it('gives up on a cell whose references fail and still loads the others', async () => {
    const onError = vi.fn();
    const { source, neighbours } = streamer(null, onError);
    source.references.mockImplementation(async (_world, gridX, gridY) => {
      if (gridX === 1 && gridY === 1) throw new Error('bad cell');
      return [reference(gridX, gridY, 0)];
    });
    await neighbours.focus(0, 0);
    await neighbours.focus(0, 0);
    expect(neighbours.loadedKeys).toHaveLength(8);
    expect(onError).toHaveBeenCalledTimes(1);
  });

  it('tries a failed cell again once the camera moves to another cell', async () => {
    const onError = vi.fn();
    const { source, neighbours } = streamer(null, onError);
    let broken = true;
    source.references.mockImplementation(async (_world, gridX, gridY) => {
      if (broken && gridX === 1 && gridY === 1) throw new Error('bad cell');
      return [reference(gridX, gridY, 0)];
    });
    await neighbours.focus(0, 0);
    broken = false;
    await neighbours.focus(1, 0);
    expect(neighbours.loadedKeys).toContain('1,1');
    expect(onError).toHaveBeenCalledTimes(1);
  });

  it('picks the reference of the cell around that a ray hits and reports the grid it came from', async () => {
    const { scene, neighbours } = streamer();
    await neighbours.focus(0, 0);
    scene.updateMatrixWorld(true);
    const mesh = scene.getObjectByName('neighbour 1,-1')?.getObjectsByProperty('isInstancedMesh', true)[0] as THREE.InstancedMesh;
    const hit = neighbours.pick(rayThrough(mesh));
    expect(hit?.grid).toEqual({ x: 1, y: -1 });
    expect(hit?.reference.formKey.startsWith('1-1')).toBe(true);
    expect(neighbours.pick(new THREE.Raycaster(new THREE.Vector3(0, 0, 1e6), new THREE.Vector3(0, 0, 1)))).toBeNull();
    const ray = rayThrough(mesh);
    scene.getObjectByName('neighbour 1,-1')?.traverse(object => { object.visible = !(object instanceof THREE.InstancedMesh); });
    expect(neighbours.pick(ray)).toBeNull();
  });

  it('requests diffuse and glow maps for neighbour cells while skipping normal and roughness maps', async () => {
    const requestedSlots: string[] = [];
    const scope = (): CellTextureBinding => ({
      requestMap: (_target, slot) => { requestedSlots.push(slot); },
      requestDecal: () => undefined,
      noteShape: () => undefined,
      terrain: { acquire: async () => null, release: () => undefined },
      scope,
      detached: scope,
      release: () => undefined,
    });
    const source = fakeSource(1);
    source.geometry.mockImplementation(async (paths: string[]) => Object.fromEntries(paths.map(path => [path, {
      fo4: true,
      shapes: [{
        name: 'wall',
        verts: [0, 0, 0, 10, 0, 0, 0, 10, 0],
        tris: [0, 1, 2],
        normals: [],
        uvs: [0, 0, 1, 0, 0, 1],
        material: {
          diffuse: 'textures/a_d.dds',
          normal: 'textures/a_n.dds',
          smoothSpec: 'textures/a_s.dds',
          glow: 'textures/a_g.dds',
          alphaBlend: false,
          alphaTest: false,
          alphaTestRef: 0,
          alpha: 1,
          twoSided: false,
          emitEnabled: false,
          emittanceColor: [0, 0, 0],
          emittanceMult: 1,
          smoothness: 0.5,
        },
      }],
    }])) as CellGeoMap);
    const neighbours = new NeighbourStreamer({
      scene: new THREE.Scene(), origin: new THREE.Vector3(), radius: 1, worldspace: 'world', store: new NeighbourStore(), source,
      skip: () => ({ x: 0, y: 0 }), textures: scope,
    });
    await neighbours.focus(0, 0);
    expect(requestedSlots).toContain('map');
    expect(requestedSlots).toContain('emissiveMap');
    expect(requestedSlots).not.toContain('normalMap');
    expect(requestedSlots).not.toContain('roughnessMap');
  });
});

function rayThrough(mesh: THREE.InstancedMesh): THREE.Raycaster {
  const instance = new THREE.Matrix4();
  mesh.getMatrixAt(0, instance);
  instance.premultiply(mesh.matrixWorld);
  const position = mesh.geometry.getAttribute('position');
  const [a, b, c] = [0, 1, 2].map(index => new THREE.Vector3().fromBufferAttribute(position, index).applyMatrix4(instance));
  const centroid = a.clone().add(b).add(c).divideScalar(3);
  const normal = new THREE.Triangle(a, b, c).getNormal(new THREE.Vector3());
  return new THREE.Raycaster(centroid.clone().addScaledVector(normal, 100), normal.negate());
}
