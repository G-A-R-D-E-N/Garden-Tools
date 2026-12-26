import * as THREE from 'three';
import { describe, expect, it, vi } from 'vitest';
import type { CellGeoMap } from './cellGeometry';
import type { CellTextureBinding } from './cellTextureHost';
import type { DistantTile } from './cellDistantLand';
import {
  DistantObjectStreamer,
  distantObjectPathFromTerrainTexture,
  tileOverlapsRange,
} from './cellDistantObjects';

function fakeTile(originX: number, originY: number, level = 4): DistantTile {
  return {
    level,
    originX,
    originY,
    side: 17,
    heights: new Float32Array(17 * 17),
    colors: new Uint8Array(17 * 17 * 3),
    texture: `Textures\\Terrain\\Commonwealth\\Commonwealth.${level}.${originX}.${originY}.DDS`,
  };
}

function fakeTextures() {
  const requested: string[] = [];
  const released = vi.fn();
  const scope = (): CellTextureBinding => ({
    requestMap: (_target, _slot, _model, rel) => { requested.push(rel); },
    requestDecal: () => undefined,
    noteShape: () => undefined,
    terrain: { acquire: async () => null, release: () => undefined },
    scope,
    detached: scope,
    release: released,
  });
  return { scope, requested, released };
}

describe('distantObjectPathFromTerrainTexture', () => {
  it('derives the matching BTO object LOD path from a terrain tile texture path', () => {
    expect(
      distantObjectPathFromTerrainTexture('Textures\\Terrain\\Commonwealth\\Commonwealth.4.8.0.DDS', 4, 8, 0),
    ).toBe('terrain/Commonwealth/objects/Commonwealth.4.8.0.bto');
    expect(distantObjectPathFromTerrainTexture('', 4, 8, 0)).toBeNull();
  });
});

describe('tileOverlapsRange', () => {
  it('detects whether a 4x4 distant tile overlaps the loaded near-cell radius', () => {
    expect(tileOverlapsRange(8, 0, 4, { x: 10, y: 0 }, 1)).toBe(true);
    expect(tileOverlapsRange(16, 0, 4, { x: 10, y: 0 }, 1)).toBe(false);
    expect(tileOverlapsRange(8, 0, 4, { x: 10, y: 0 }, -1)).toBe(false);
  });
});

describe('DistantObjectStreamer', () => {
  it('loads BTO meshes at the tile world position, hides tiles overlapping near cells, and releases on unload', async () => {
    const group = new THREE.Group();
    const textures = fakeTextures();
    const loadGeometry = vi.fn(async (paths: string[]): Promise<CellGeoMap> => Object.fromEntries(paths.map(path => [path, {
      fo4: true,
      shapes: [{
        name: 'obj-at',
        verts: [0, 0, 0, 100, 0, 0, 0, 100, 0],
        tris: [0, 1, 2],
        normals: [],
        uvs: [0, 0, 1, 0, 0, 1],
        vertexColors: [0.1, 0.1, 0.1, 1, 0.1, 0.1, 0.1, 1, 0.1, 0.1, 0.1, 1],
        textures: [{ slot: 0, path: 'textures/terrain/commonwealth/objects/commonwealthobjects.dds' }],
      }],
    }])));
    const streamer = new DistantObjectStreamer({
      group,
      origin: new THREE.Vector3(40960, 0, 0),
      nearRadius: 1,
      loadGeometry,
      textures: textures.scope,
    });
    streamer.focus(10, 0);
    streamer.enqueueTile(fakeTile(16, 0));
    streamer.enqueueTile(fakeTile(8, 0));
    await vi.waitFor(() => expect(streamer.loadedKeys).toEqual(['16,0', '8,0']));
    const farTile = group.getObjectByName('distant objects 16,0')!;
    const nearTile = group.getObjectByName('distant objects 8,0')!;
    expect(farTile.position.x).toBe(-40960);
    expect(farTile.visible).toBe(true);
    expect(nearTile.visible).toBe(false);
    const mesh = farTile.children[0] as THREE.Mesh;
    const mat = mesh.material as THREE.MeshStandardMaterial;
    expect(mat.alphaTest).toBe(0.5);
    expect(mat.vertexColors).toBe(false);
    expect(mat.side).toBe(THREE.DoubleSide);
    expect(textures.requested).toContain('textures/terrain/commonwealth/objects/commonwealthobjects.dds');

    streamer.focus(17, 0);
    expect(farTile.visible).toBe(false);
    expect(nearTile.visible).toBe(true);

    streamer.unloadTile('16,0');
    expect(group.getObjectByName('distant objects 16,0')).toBeUndefined();
    expect(textures.released).toHaveBeenCalledTimes(1);
    streamer.dispose();
    expect(group.children).toHaveLength(0);
  });

  it('ignores stale in-flight loads and failures after unloadTile, including re-enqueued tiles', async () => {
    const group = new THREE.Group();
    const textures = fakeTextures();
    const resolvers: ((map: CellGeoMap) => void)[] = [];
    const rejectors: ((err: Error) => void)[] = [];
    const loadGeometry = vi.fn(() => new Promise<CellGeoMap>((resolve, reject) => {
      resolvers.push(resolve);
      rejectors.push(reject);
    }));
    const validGeo = (path: string): CellGeoMap => ({
      [path]: {
        fo4: true,
        shapes: [{
          name: 'obj',
          verts: [0, 0, 0, 10, 0, 0, 0, 10, 0],
          tris: [0, 1, 2],
          normals: [],
          uvs: [0, 0, 1, 0, 0, 1],
          textures: [{ slot: 0, path: 'textures/terrain/commonwealth/objects/commonwealthobjects.dds' }],
        }],
      },
    });
    const streamer = new DistantObjectStreamer({
      group,
      origin: new THREE.Vector3(),
      nearRadius: 1,
      loadGeometry,
      textures: textures.scope,
    });
    const tile = fakeTile(16, 0);
    const btoPath = 'terrain/Commonwealth/objects/Commonwealth.4.16.0.bto';
    streamer.enqueueTile(tile);
    await vi.waitFor(() => expect(loadGeometry).toHaveBeenCalledTimes(1));

    streamer.unloadTile('16,0');
    resolvers[0](validGeo(btoPath));
    await new Promise(resolve => setTimeout(resolve, 0));
    expect(streamer.loadedKeys).toEqual([]);
    expect(group.getObjectByName('distant objects 16,0')).toBeUndefined();

    streamer.enqueueTile(tile);
    await vi.waitFor(() => expect(loadGeometry).toHaveBeenCalledTimes(2));
    streamer.unloadTile('16,0');
    streamer.enqueueTile(tile);
    rejectors[1](new Error('stale failure'));
    await vi.waitFor(() => expect(loadGeometry).toHaveBeenCalledTimes(3));
    resolvers[2](validGeo(btoPath));
    await vi.waitFor(() => expect(streamer.loadedKeys).toEqual(['16,0']));
    expect(group.getObjectByName('distant objects 16,0')).toBeDefined();
    streamer.dispose();
  });
});
