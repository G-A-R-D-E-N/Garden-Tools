import * as THREE from 'three';
import { describe, expect, it, vi } from 'vitest';
import {
  buildTerrainGeometry, createCellTerrain, gridOfPosition, makeTerrainMaterial, parseWorldTerrain, TerrainStreamer,
  TERRAIN_CELL_UNITS, TERRAIN_GRID, TERRAIN_RETRY_MS,
} from './cellTerrain';

const vertices = TERRAIN_GRID * TERRAIN_GRID;

function base64(bytes: Uint8Array): string {
  let text = '';
  for (const byte of bytes) text += String.fromCharCode(byte);
  return btoa(text);
}

function rawCell(gridX: number, gridY: number, height = 0, layers = ['landscape\\dirt01_d.dds'],
  colors: string | null = null) {
  const heights = new Float32Array(vertices).fill(height);
  return {
    gridX,
    gridY,
    cellFormKey: `00${gridX}${gridY}:Test.esm`,
    heights: base64(new Uint8Array(heights.buffer)),
    colors,
    layers: layers.map(diffuse => ({ diffuse, weights: base64(new Uint8Array(vertices).fill(255)) })),
  };
}

function worldJson(cells: ReturnType<typeof rawCell>[], malformedCells = 0): string {
  return JSON.stringify({ cells, malformedCells });
}

describe('parseWorldTerrain', () => {
  it('decodes heights, colours and layer weights and keeps at most four layers', () => {
    const colors = base64(new Uint8Array(vertices * 3).fill(200));
    const cell = rawCell(2, -1, 512, ['a.dds', 'b.dds', 'c.dds', 'd.dds', 'e.dds'], colors);
    const parsed = parseWorldTerrain(worldJson([cell], 1));
    expect(parsed.malformedCells).toBe(1);
    expect(parsed.cells).toHaveLength(1);
    expect(parsed.cells[0].heights[vertices - 1]).toBe(512);
    expect(parsed.cells[0].colors?.[0]).toBe(200);
    expect(parsed.cells[0].layers.map(layer => layer.diffuse)).toEqual(['a.dds', 'b.dds', 'c.dds', 'd.dds']);
    expect(parsed.cells[0].layers[0].weights[0]).toBe(255);
  });

  it('skips a cell whose heights are not a full 33 by 33 grid', () => {
    const short = { ...rawCell(0, 0), heights: base64(new Uint8Array(16)) };
    expect(parseWorldTerrain(worldJson([short, rawCell(1, 0)])).cells.map(cell => cell.gridX)).toEqual([1]);
  });
});

describe('buildTerrainGeometry', () => {
  it('places vertices on the 128 unit grid of the cell, relative to the scene origin', () => {
    const [cell] = parseWorldTerrain(worldJson([rawCell(1, 2, 300)])).cells;
    const origin = new THREE.Vector3(4096, 8192, 100);
    const geometry = buildTerrainGeometry(cell, origin);
    const position = geometry.getAttribute('position');
    const northEast = vertices - 1;
    expect(position.getX(0)).toBe(0);
    expect(position.getY(0)).toBe(0);
    expect(position.getZ(0)).toBe(200);
    expect(position.getX(northEast)).toBe(TERRAIN_CELL_UNITS);
    expect(position.getY(northEast)).toBe(TERRAIN_CELL_UNITS);
    expect(geometry.getIndex()?.count).toBe((TERRAIN_GRID - 1) * (TERRAIN_GRID - 1) * 6);
    expect(geometry.getAttribute('terrainWeights').getX(0)).toBeCloseTo(1);
    expect(geometry.getAttribute('terrainWeights').getY(0)).toBe(0);
  });
});

describe('makeTerrainMaterial', () => {
  it('marks a layer as textured only once its texture arrives', () => {
    const material = makeTerrainMaterial(false);
    expect(material.terrainUniforms.terrainHasMap.value.toArray()).toEqual([0, 0, 0, 0]);
    const texture = new THREE.Texture();
    material.setLayerTexture(1, texture);
    expect(material.terrainUniforms.terrainMap1.value).toBe(texture);
    expect(material.terrainUniforms.terrainHasMap.value.toArray()).toEqual([0, 1, 0, 0]);
  });
});

describe('TerrainStreamer', () => {
  function streamer() {
    const group = new THREE.Group();
    const fetchTerrain = vi.fn(async (x: number, y: number, radius: number) => {
      const cells = [];
      for (let gy = y - radius; gy <= y + radius; gy++) {
        for (let gx = x - radius; gx <= x + radius; gx++) cells.push(rawCell(gx, gy));
      }
      return worldJson(cells);
    });
    const acquire = vi.fn(async () => new THREE.Texture());
    const release = vi.fn();
    const stream = new TerrainStreamer({
      group, origin: new THREE.Vector3(), radius: 1, fetchTerrain, textures: { acquire, release },
    });
    return { group, fetchTerrain, acquire, release, stream };
  }

  it('loads the cells around the focus once and keeps them while the focus stays in the same cell', async () => {
    const { group, fetchTerrain, acquire, stream } = streamer();
    await stream.focus(0, 0);
    await stream.focus(0, 0);
    expect(fetchTerrain).toHaveBeenCalledTimes(1);
    expect(group.children).toHaveLength(9);
    expect(acquire).toHaveBeenCalledTimes(9);
  });

  it('asks again with the new radius when the range changes and adds the outer ring', async () => {
    const { group, fetchTerrain, stream } = streamer();
    await stream.focus(0, 0);
    stream.setRadius(2);
    await stream.focus(0, 0);
    expect(fetchTerrain).toHaveBeenCalledTimes(2);
    expect(fetchTerrain.mock.calls[1][2]).toBe(2);
    expect(group.children).toHaveLength(25);
  });

  it('drops the outer ring at once when the range narrows, so it never sits under distant land', async () => {
    const { group, release, stream } = streamer();
    stream.setRadius(2);
    await stream.focus(0, 0);
    expect(group.children).toHaveLength(25);
    stream.setRadius(1);
    expect(group.children).toHaveLength(9);
    expect(release).toHaveBeenCalledTimes(16);
    await stream.focus(0, 0);
    expect(group.children).toHaveLength(9);
  });

  it('drops cells more than one ring beyond the radius and releases their textures as the focus moves', async () => {
    const { group, release, stream } = streamer();
    await stream.focus(0, 0);
    await stream.focus(3, 0);
    expect(stream.loadedKeys.filter(key => key.startsWith('-1,') || key.startsWith('0,'))).toEqual([]);
    expect(stream.loadedKeys).toContain('1,0');
    expect(stream.loadedKeys).toContain('4,1');
    expect(release).toHaveBeenCalledTimes(6);
    expect(group.children).toHaveLength(12);
    stream.dispose();
    expect(group.children).toHaveLength(0);
    expect(release).toHaveBeenCalledTimes(18);
  });

  it('finds the grid cell under a scene position', () => {
    expect(gridOfPosition(-10, 5000, new THREE.Vector3(0, 0, 0))).toEqual({ x: -1, y: 1 });
    expect(gridOfPosition(-10, 5000, new THREE.Vector3(4096, 0, 0))).toEqual({ x: 0, y: 1 });
  });

  it('follows the camera target to the grid cell under it and removes the ground on dispose', async () => {
    const scene = new THREE.Scene();
    const origin = new THREE.Vector3(TERRAIN_CELL_UNITS * 10, 0, 0);
    const fetchTerrain = vi.fn(async (x: number, y: number) => worldJson([rawCell(x, y)]));
    const textures = { acquire: vi.fn(async () => null), release: vi.fn() };
    const view = createCellTerrain(scene, origin, fetchTerrain, textures);
    view.follow(new THREE.Vector3(10, 10, 0));
    view.follow(new THREE.Vector3(20, 20, 0));
    await vi.waitFor(() => expect(scene.getObjectByName('terrain')?.children.length).toBe(1));
    expect(fetchTerrain).toHaveBeenCalledTimes(1);
    expect(fetchTerrain.mock.calls[0].slice(0, 2)).toEqual([10, 0]);
    view.dispose();
    expect(scene.getObjectByName('terrain')).toBeUndefined();
    expect(textures.release).toHaveBeenCalledTimes(1);
  });

  it('warns when the ground cannot be read or some LAND records around the camera are broken', async () => {
    const warn = vi.spyOn(console, 'warn').mockImplementation(() => undefined);
    try {
      const scene = new THREE.Scene();
      const textures = { acquire: vi.fn(async () => null), release: vi.fn() };
      const broken = createCellTerrain(scene, new THREE.Vector3(), vi.fn(async () => worldJson([], 2)), textures);
      broken.follow(new THREE.Vector3(10, 10, 0));
      await vi.waitFor(() => expect(warn).toHaveBeenCalledWith(expect.stringContaining('2 LAND record(s) around grid 0,0')));
      broken.dispose();
      const failing = createCellTerrain(scene, new THREE.Vector3(), vi.fn(async () => { throw new Error('read failed'); }), textures);
      failing.follow(new THREE.Vector3(10, 10, 0));
      await vi.waitFor(() => expect(warn).toHaveBeenCalledWith(expect.stringContaining('could not be read'), expect.any(Error)));
      failing.dispose();
    } finally {
      warn.mockRestore();
    }
  });

  it('waits before asking again for a grid cell whose terrain failed to load', async () => {
    vi.useFakeTimers();
    try {
      const { streamer: terrain, fetchTerrain } = failingStreamer();
      await terrain.focus(0, 0);
      await terrain.focus(0, 0);
      expect(fetchTerrain).toHaveBeenCalledTimes(1);
      vi.advanceTimersByTime(TERRAIN_RETRY_MS);
      await terrain.focus(0, 0);
      expect(fetchTerrain).toHaveBeenCalledTimes(2);
    } finally {
      vi.useRealTimers();
    }
  });

  it('releases each terrain cell own lease when cells unload out of acquisition order', async () => {
    const group = new THREE.Group();
    const sharedPath = 'landscape\\shared_d.dds';
    const released: string[] = [];
    let nextId = 0;
    const acquireLease = vi.fn(() => {
      const id = `lease-${++nextId}`;
      return { promise: Promise.resolve(new THREE.Texture()), release: () => { released.push(id); } };
    });
    const fetchTerrain = vi.fn(async (x: number, y: number) => {
      if (x === 0) return worldJson([rawCell(0, 0, 0, [sharedPath]), rawCell(1, 0, 0, [sharedPath])]);
      return worldJson([rawCell(x, y, 0, [sharedPath])]);
    });
    const stream = new TerrainStreamer({
      group,
      origin: new THREE.Vector3(),
      radius: 1,
      fetchTerrain,
      textures: { acquire: async () => null, acquireLease, release: vi.fn() },
    });
    await stream.focus(0, 0);
    await stream.focus(-2, 0);
    expect(released).toEqual(['lease-2']);
    stream.dispose();
    expect(released).toEqual(['lease-2', 'lease-1', 'lease-3']);
  });
});

function failingStreamer() {
  const fetchTerrain = vi.fn(async () => { throw new Error('read failed'); });
  const streamer = new TerrainStreamer({
    group: new THREE.Group(), origin: new THREE.Vector3(), radius: 1, fetchTerrain,
    textures: { acquire: async () => null, release: () => undefined }, onError: () => undefined,
  });
  return { streamer, fetchTerrain };
}
