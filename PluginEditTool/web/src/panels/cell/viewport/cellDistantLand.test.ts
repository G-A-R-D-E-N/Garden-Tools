import * as THREE from 'three';
import { afterEach, describe, expect, it, vi } from 'vitest';
import {
  DISTANT_RETRY_MS,
  DistantLandStreamer,
  distantTileIndex,
  parseDistantTile,
  wantedDistantTiles,
  type DistantLandOptions,
  type DistantTile,
} from './cellDistantLand';

const SIDE = 17;

function base64(bytes: Uint8Array): string {
  let text = '';
  for (const byte of bytes) text += String.fromCharCode(byte);
  return btoa(text);
}

function tileJson(originX: number, originY: number, holes: number[] = []): string {
  const heights = new Float32Array(SIDE * SIDE).map((_, i) => i);
  for (const hole of holes) heights[hole] = Number.NaN;
  const colors = new Uint8Array(SIDE * SIDE * 3).fill(128);
  return JSON.stringify({
    level: 4, originX, originY, side: SIDE, landCells: 16,
    heights: base64(new Uint8Array(heights.buffer)), colors: base64(colors),
    texture: `Textures\\Terrain\\TestWorld\\TestWorld.4.${originX}.${originY}.DDS`,
  });
}

function emptyJson(originX: number, originY: number): string {
  return JSON.stringify({ level: 4, originX, originY, landCells: 0 });
}

function tile(holes: number[] = []): DistantTile {
  const parsed = parseDistantTile(tileJson(0, 0, holes)).tile;
  if (!parsed) throw new Error('tile did not parse');
  return parsed;
}

afterEach(() => { vi.useRealTimers(); });

describe('distant land tiles', () => {
  it('parses a tile and answers nothing for a tile without land', () => {
    const parsed = tile([5]);
    expect(parsed.side).toBe(SIDE);
    expect(parsed.heights[3]).toBe(3);
    expect(Number.isNaN(parsed.heights[5])).toBe(true);
    expect(parsed.colors.length).toBe(SIDE * SIDE * 3);
    expect(parsed.texture).toBe('Textures\\Terrain\\TestWorld\\TestWorld.4.0.0.DDS');
    expect(parseDistantTile(emptyJson(4, 0))).toEqual({ tile: null, malformedCells: 0 });
    expect(() => parseDistantTile(JSON.stringify({ landCells: 2, side: SIDE, heights: '', colors: '' }))).toThrow();
  });

  it('lists the tiles around a cell nearest first', () => {
    const tiles = wantedDistantTiles(1, 1, 4, 4);
    expect(tiles).toHaveLength(9);
    expect(tiles[0]).toEqual({ x: 0, y: 0 });
    expect(tiles.map(t => t.x).sort((a, b) => a - b)[0]).toBe(-4);
    expect(tiles.map(t => t.y).sort((a, b) => b - a)[0]).toBe(4);
  });

  it('leaves out the quads of hidden cells and the quads that touch a hole', () => {
    expect(distantTileIndex(tile(), () => false)).toHaveLength(16 * 16 * 6);
    expect(distantTileIndex(tile(), (x, y) => x === 0 && y === 0)).toHaveLength((256 - 16) * 6);
    expect(distantTileIndex(tile([SIDE + 1]), () => false)).toHaveLength((256 - 4) * 6);
  });
});

describe('DistantLandStreamer', () => {
  function setup(fetchTile: (level: number, x: number, y: number) => Promise<string>,
    report: Pick<DistantLandOptions, 'onError' | 'onMalformed'> = {}) {
    const group = new THREE.Group();
    const texture = new THREE.Texture();
    const acquired: string[] = [];
    const released: string[] = [];
    const fetch = vi.fn(fetchTile);
    const streamer = new DistantLandStreamer({
      group,
      origin: new THREE.Vector3(),
      radius: 4,
      nearRadius: 0,
      fetchTile: fetch,
      textures: {
        acquire: async path => { acquired.push(path); return texture; },
        release: path => { released.push(path); },
      },
      ...report,
    });
    return { group, texture, acquired, released, streamer, fetch };
  }

  it('loads the land tiles around the focus, hides the focus cell and textures each tile', async () => {
    const { group, texture, acquired, streamer } = setup(async (_level, x, y) => (
      x === 0 && y === 0 ? tileJson(x, y) : emptyJson(x, y)
    ));
    await streamer.focus(1, 1);
    await Promise.resolve();
    expect(streamer.loadedKeys).toEqual(['0,0']);
    expect(group.children).toHaveLength(1);
    const mesh = group.children[0] as THREE.Mesh;
    expect(mesh.geometry.index?.count).toBe((256 - 16) * 6);
    expect(acquired).toEqual(['Textures\\Terrain\\TestWorld\\TestWorld.4.0.0.DDS']);
    expect((mesh.material as THREE.MeshStandardMaterial).map).toBe(texture);
    expect(texture.wrapS).toBe(THREE.ClampToEdgeWrapping);
  });

  it('opens or closes the hole under the loaded ground when the ground range changes', async () => {
    const { group, streamer } = setup(async (_level, x, y) => (x === 0 && y === 0 ? tileJson(x, y) : emptyJson(x, y)));
    await streamer.focus(1, 1);
    const mesh = group.children[0] as THREE.Mesh;
    streamer.setNearRadius(1);
    expect(mesh.geometry.index?.count).toBe((256 - 9 * 16) * 6);
    streamer.setNearRadius(-1);
    expect(mesh.geometry.index?.count).toBe(256 * 6);
  });

  it('drops far tiles with their textures when the focus moves away, and on dispose', async () => {
    const { group, released, streamer } = setup(async (_level, x, y) => tileJson(x, y));
    await streamer.focus(1, 1);
    expect(streamer.loadedKeys).toHaveLength(9);
    await streamer.focus(40, 1);
    expect(streamer.loadedKeys.every(key => Number(key.split(',')[0]) >= 32)).toBe(true);
    expect(released).toHaveLength(9);
    streamer.dispose();
    expect(group.children).toHaveLength(0);
    expect(released).toHaveLength(18);
  });

  it('retries a tile that failed once the retry time has passed', async () => {
    vi.useFakeTimers();
    let fail = true;
    const { streamer, fetch } = setup(async (_level, x, y) => {
      if (fail && x === 0 && y === 0) throw new Error('busy');
      return emptyJson(x, y);
    });
    await streamer.focus(1, 1);
    expect(streamer.loadedKeys).toEqual([]);
    fail = false;
    await streamer.focus(1, 1);
    vi.advanceTimersByTime(DISTANT_RETRY_MS);
    const before = fetch.mock.calls.length;
    await streamer.focus(1, 1);
    expect(fetch.mock.calls.length).toBe(before + 1);
    expect(fetch.mock.calls.at(-1)).toEqual([4, 0, 0]);
  });

  it('reports a tile that cannot be read and a tile whose LAND records are broken', async () => {
    const onError = vi.fn();
    const onMalformed = vi.fn();
    const { streamer, fetch } = setup(async (_level, x, y) => {
      if (x === 0 && y === 0) throw new Error('busy');
      if (x === 4 && y === 0) return JSON.stringify({ level: 4, originX: x, originY: y, landCells: 0, malformedCells: 3 });
      return emptyJson(x, y);
    }, { onError, onMalformed });
    await streamer.focus(1, 1);
    expect(onError).toHaveBeenCalledWith(new Error('busy'));
    expect(onMalformed).toHaveBeenCalledWith(3, 4, 0);
    const calls = fetch.mock.calls.length;
    await streamer.focus(1, 1);
    expect(fetch.mock.calls.length).toBe(calls);
  });

  it('forgets a failed tile once it is out of view, so the next focus asks for nothing', async () => {
    vi.useFakeTimers();
    const { streamer, fetch } = setup(async (_level, x, y) => {
      if (x === 0 && y === 0) throw new Error('busy');
      return emptyJson(x, y);
    });
    await streamer.focus(1, 1);
    expect(streamer.failedKeys).toEqual(['0,0']);
    await streamer.focus(9, 9);
    expect(streamer.failedKeys).toEqual([]);
    vi.advanceTimersByTime(DISTANT_RETRY_MS);
    const calls = fetch.mock.calls.length;
    await streamer.focus(9, 9);
    expect(fetch.mock.calls.length).toBe(calls);
  });

  it('does not keep a failure for a tile that left the view while its read was in flight', async () => {
    vi.useFakeTimers();
    let fail: (error: Error) => void = () => undefined;
    const { streamer, fetch } = setup((_level, x, y) => {
      if (x === 0 && y === 0) return new Promise<string>((_resolve, reject) => { fail = reject; });
      return Promise.resolve(emptyJson(x, y));
    });
    const first = streamer.focus(1, 1);
    await Promise.resolve();
    await streamer.focus(9, 9);
    fail(new Error('busy'));
    await first;
    expect(streamer.failedKeys).toEqual([]);
    await streamer.focus(9, 9);
    vi.advanceTimersByTime(DISTANT_RETRY_MS);
    const calls = fetch.mock.calls.length;
    await streamer.focus(9, 9);
    expect(fetch.mock.calls.length).toBe(calls);
  });
});
