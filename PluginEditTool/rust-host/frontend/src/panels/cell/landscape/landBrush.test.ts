import { describe, expect, it, afterEach, vi } from 'vitest';
import { applyColorBrush, applyHeightBrush, brushWeight, displayColors, paintTexture, quadrantsAt, snapHeight, stepsRepresentable, vertexSpot } from './landBrush';
import { ALPHA_CELLS, LAND_GRID, LAND_VERTICES, canAddTexture, paintPayload, parseLandPaint, quadrantSlots, type LandLayer, type LandPaintData } from './landModel';
import * as THREE from 'three';
import { LandscapeSession, type LandscapeCallbacks, type LandscapeData, type LandscapeSettings } from './landSession';
import { createLandTextureLoader, landTextureSources, type LandTextureSources } from './landTextures';
import { buildTerrainMesh, passColors, quadrantIndices } from './landTerrainMesh';

describe('landBrush', () => {
  const brush = { radius: 256, falloff: 0.5, strength: 1 };
  const flat = (height: number) => new Array<number>(LAND_VERTICES).fill(height);
  const at = (column: number, row: number) => row * LAND_GRID + column;

  const base = (quadrant: number, texture: string): LandLayer =>
    ({ base: true, quadrant, layer: 65535, texture, textureName: texture, alpha: null });
  const layer = (quadrant: number, texture: string, order: number, cell = -1, value = 1): LandLayer => {
    const alpha = new Array<number>(ALPHA_CELLS).fill(0);
    if (cell >= 0) alpha[cell] = value;
    return { base: false, quadrant, layer: order, texture, textureName: texture, alpha };
  };

  describe('brush weight', () => {
    it('is full inside the hard core, smooth in the falloff band and zero outside', () => {
      expect(brushWeight(0, brush)).toBe(1);
      expect(brushWeight(128, brush)).toBe(1);
      expect(brushWeight(192, brush)).toBeCloseTo(0.5, 5);
      expect(brushWeight(256, brush)).toBe(0);
      expect(brushWeight(300, brush)).toBe(0);
      expect(brushWeight(10, { ...brush, falloff: 0 })).toBe(1);
    });
  });

  describe('height tools', () => {
    it('raise and lower move only the vertices inside the radius, strongest at the centre', () => {
      const work = flat(0);
      const spot = vertexSpot(16, 16);
      const soft = { ...brush, falloff: 1 };
      expect(applyHeightBrush(work, 'raise', spot, soft, 0)).toBe(true);
      expect(work[at(16, 16)]).toBeGreaterThan(work[at(17, 16)]);
      expect(work[at(17, 16)]).toBeGreaterThan(0);
      expect(work[at(19, 16)]).toBe(0);
      applyHeightBrush(work, 'lower', spot, soft, 0);
      expect(work[at(16, 16)]).toBeCloseTo(0, 5);
    });

    it('flatten pulls toward the target and smooth averages a spike with its neighbours', () => {
      const work = flat(100);
      work[at(16, 16)] = 300;
      applyHeightBrush(work, 'flatten', vertexSpot(16, 16), { ...brush, strength: 0.5 }, 100);
      expect(work[at(16, 16)]).toBeCloseTo(200, 5);
      const spike = flat(0);
      spike[at(16, 16)] = 90;
      applyHeightBrush(spike, 'smooth', vertexSpot(16, 16), { radius: 130, falloff: 0, strength: 1 }, 0);
      expect(spike[at(16, 16)]).toBeCloseTo(10, 5);
    });

    it('a brush at the edge of the grid does not read or write outside it', () => {
      const work = flat(0);
      expect(applyHeightBrush(work, 'raise', vertexSpot(0, 0), brush, 0)).toBe(true);
      expect(work).toHaveLength(LAND_VERTICES);
    });

    it('snaps to whole 8 unit steps and limits only the steps between neighbours', () => {
      expect(snapHeight(13)).toBe(16);
      expect(snapHeight(11)).toBe(8);
      expect(snapHeight(-12)).toBe(-16);
      const ledge = flat(0);
      ledge[at(1, 0)] = 8 * 127;
      expect(stepsRepresentable(ledge)).toBe(true);
      expect(stepsRepresentable(flat(8 * 1000))).toBe(true);
      const cliff = flat(0);
      cliff[at(5, 0)] = 8 * 200;
      expect(stepsRepresentable(cliff)).toBe(false);
      const down = flat(0);
      down[at(0, 3)] = -8 * 129;
      expect(stepsRepresentable(down)).toBe(false);
    });
  });

  describe('vertex colour', () => {
    it('blends toward the colour with the brush weight', () => {
      const work = new Array<number>(LAND_VERTICES * 3).fill(255);
      expect(applyColorBrush(work, [0, 0, 0], vertexSpot(16, 16), { ...brush, strength: 0.5 })).toBe(true);
      expect(work[at(16, 16) * 3]).toBeCloseTo(127.5, 5);
      expect(work[at(25, 16) * 3]).toBe(255);
    });
  });

  describe('quadrant seams', () => {
    it('maps a vertex to every alpha grid that contains it', () => {
      expect(quadrantsAt(3, 4)).toEqual([{ quadrant: 0, cell: 4 * 17 + 3 }]);
      expect(quadrantsAt(16, 3).map(q => q.quadrant)).toEqual([0, 1]);
      expect(quadrantsAt(16, 16).map(q => q.quadrant)).toEqual([0, 1, 2, 3]);
      expect(quadrantsAt(32, 32)).toEqual([{ quadrant: 3, cell: 16 * 17 + 16 }]);
      expect(quadrantsAt(20, 5)).toEqual([{ quadrant: 1, cell: 5 * 17 + 4 }]);
    });

    it('painting on the shared edge writes both quadrants so no seam shows', () => {
      const layers = [base(0, 'A'), base(1, 'A')];
      const result = paintTexture(layers, 'B', 'B', vertexSpot(16, 8), { radius: 100, falloff: 0, strength: 1 });
      const painted = result.layers.filter(l => !l.base);
      expect(painted.map(l => l.quadrant).sort()).toEqual([0, 1]);
      const left = painted.find(l => l.quadrant === 0)!;
      const right = painted.find(l => l.quadrant === 1)!;
      expect(left.alpha![8 * 17 + 16]).toBe(1);
      expect(right.alpha![8 * 17 + 0]).toBe(1);
    });
  });

  describe('texture painting and the six texture limit', () => {
    it('adds a layer, raises it toward one and lowers the layers above it', () => {
      const layers = [base(0, 'A'), layer(0, 'B', 0, 5 * 17 + 5, 0.8)];
      const spot = vertexSpot(5, 5);
      const first = paintTexture(layers, 'C', 'C', spot, { radius: 64, falloff: 0, strength: 0.5 });
      expect(first.changed).toBe(true);
      const c = first.layers.find(l => l.texture === 'C')!;
      const b = first.layers.find(l => l.texture === 'B')!;
      expect(c.layer).toBe(1);
      expect(c.alpha![5 * 17 + 5]).toBeCloseTo(0.5, 5);
      expect(b.alpha![5 * 17 + 5]).toBeCloseTo(0.4, 5);
      expect(layers[1].alpha![5 * 17 + 5]).toBe(0.8);
    });

    it('painting the base texture fades every layer and frees the slot of an emptied one', () => {
      const layers = [base(0, 'A'), layer(0, 'B', 0, 5 * 17 + 5, 0.8)];
      const result = paintTexture(layers, 'A', 'A', vertexSpot(5, 5), { radius: 64, falloff: 0, strength: 1 });
      expect(result.layers.map(l => l.texture)).toEqual(['A']);
    });

    it('refuses a seventh texture in a quadrant and reports which quadrant is full', () => {
      const six = [base(0, 'T0'), ...[1, 2, 3, 4, 5].map(n => layer(0, `T${n}`, n - 1, 1, 1))];
      expect(canAddTexture(six, 0, 'T9')).toBe(false);
      expect(canAddTexture(six, 0, 'T3')).toBe(true);
      expect(canAddTexture(six, 1, 'T9')).toBe(true);
      const result = paintTexture(six, 'T9', 'T9', vertexSpot(8, 8), { radius: 64, falloff: 0, strength: 1 });
      expect(result.blocked).toEqual([0]);
      expect(result.changed).toBe(false);
      expect(result.layers.some(l => l.texture === 'T9')).toBe(false);
    });

    it('still paints an existing texture of a full quadrant', () => {
      const six = [base(0, 'T0'), ...[1, 2, 3, 4, 5].map(n => layer(0, `T${n}`, n - 1, 1, 1))];
      const result = paintTexture(six, 'T2', 'T2', vertexSpot(8, 8), { radius: 64, falloff: 0, strength: 1 });
      expect(result.blocked).toEqual([]);
      expect(result.changed).toBe(true);
    });
  });

  describe('landscape model', () => {
    const data = (layers: LandLayer[]): LandPaintData => ({
      cellFormKey: 'c', landFormKey: 'l', hasColors: false, colors: new Array<number>(LAND_VERTICES * 3).fill(255), layers,
    });

    it('counts distinct textures per quadrant, base included, and flags over-limit data', () => {
      const many = [base(2, 'T0'), ...[1, 2, 3, 4, 5, 6].map(n => layer(2, `T${n}`, n - 1, 1)), layer(2, 'T1', 9, 2)];
      const slots = quadrantSlots(many);
      expect(slots[2]).toMatchObject({ used: 7, limit: 6, over: true, full: true });
      expect(slots[0]).toMatchObject({ used: 0, over: false, full: false });
      expect(quadrantSlots([base(1, 'A'), layer(1, 'B', 0)])[1]).toMatchObject({ used: 2, full: false });
    });

    it('builds a payload with only the named parts and no alpha for a base layer', () => {
      const paint = data([base(0, 'A'), layer(0, 'B', 0, 3, 0.5)]);
      paint.colors[0] = 300.4;
      expect(paintPayload(paint, { colors: true }).layers).toBeUndefined();
      expect(paintPayload(paint, { colors: true }).colors![0]).toBe(255);
      const layers = paintPayload(paint, { layers: true }).layers!;
      expect(layers[0]).not.toHaveProperty('alpha');
      expect(layers[1].alpha).toHaveLength(ALPHA_CELLS);
    });

    it('keeps layers with a null texture in the payload', () => {
      const orphan: LandLayer = { ...layer(0, 'X', 0, 2), texture: null, textureName: '' };
      const orphanBase: LandLayer = { ...base(1, 'X'), texture: null, textureName: '' };
      const result = paintTexture([base(0, 'A'), orphan, orphanBase], 'B', 'B', vertexSpot(5, 5), { radius: 64, falloff: 0, strength: 1 });
      const layers = paintPayload(data(result.layers), { layers: true }).layers!;
      expect(layers.filter(l => l.texture === null).map(l => [l.base, l.quadrant])).toEqual([[false, 0], [true, 1]]);
      expect(layers).toHaveLength(result.layers.length);
    });

    it('parses the backend reply and fills white colours when the LAND has no VCLR', () => {
      const raw = JSON.stringify({
        cellFormKey: 'c', landFormKey: 'l', hasColors: false, colors: [],
        layers: [{ base: true, quadrant: 0, layer: 65535, texture: 'A', textureName: 'TexA', alpha: null }],
      });
      const parsed = parseLandPaint(raw);
      expect(parsed.colors).toHaveLength(LAND_VERTICES * 3);
      expect(parsed.colors[0]).toBe(255);
      expect(parsed.layers[0].textureName).toBe('TexA');
      expect(() => parseLandPaint('{"cellFormKey":"c"}')).toThrow();
      expect(() => parseLandPaint(JSON.stringify({ cellFormKey: 'c', layers: [{ quadrant: 7 }] }))).toThrow();
    });

    it('shades painted vertices with a different colour from the base', () => {
      const before = displayColors([base(0, 'A')], data([]).colors);
      const after = displayColors([base(0, 'A'), layer(0, 'B', 0, 5 * 17 + 5, 1)], data([]).colors);
      const vertex = (5 * LAND_GRID + 5) * 3;
      expect([after[vertex], after[vertex + 1], after[vertex + 2]]).not.toEqual([before[vertex], before[vertex + 1], before[vertex + 2]]);
      expect(after[0]).toBe(before[0]);
    });
  });
});

describe('landSession', () => {
  const settings = (over: Partial<LandscapeSettings> = {}): LandscapeSettings => ({
    active: true, tool: 'raise', brush: { radius: 300, falloff: 0, strength: 1 }, texture: null, color: [0, 0, 0], ...over,
  });

  const paintData = (): LandPaintData => ({
    cellFormKey: 'c', landFormKey: 'l', hasColors: false, colors: new Array<number>(LAND_VERTICES * 3).fill(255),
    layers: [{ base: true, quadrant: 0, layer: 65535, texture: 'A', textureName: 'A', alpha: null }],
  });

  const landData = (paint: LandPaintData | null = paintData()): LandscapeData => ({
    origin: { x: 0, y: 0 }, heights: new Array<number>(LAND_VERTICES).fill(0), paint,
  });

  const centre = LAND_GRID * 16 + 16;
  let sessions: LandscapeSession[] = [];

  const setup = (current: LandscapeSettings, commit: LandscapeCallbacks['commit'] = async () => null, data: LandscapeData | null = landData()) => {
    const mount = document.createElement('div');
    const canvas = document.createElement('canvas');
    mount.appendChild(canvas);
    document.body.appendChild(mount);
    canvas.getBoundingClientRect = () => ({ left: 0, top: 0, width: 800, height: 600, right: 800, bottom: 600, x: 0, y: 0, toJSON: () => ({}) });
    const camera = new THREE.PerspectiveCamera(55, 800 / 600, 1, 100000);
    camera.up.set(0, 1, 0);
    camera.position.set(2048, 2048, 6000);
    camera.lookAt(2048, 2048, 0);
    camera.updateMatrixWorld();
    const controls = { enabled: true };
    const scene = new THREE.Scene();
    const calls = {
      settings: vi.fn(() => current), commit: vi.fn(commit), slots: vi.fn(), notify: vi.fn(), toggle: vi.fn(),
    };
    const session = new LandscapeSession(
      { scene, camera, canvas, controls, worldCenter: new THREE.Vector3(), paneActive: () => true }, calls);
    sessions.push(session);
    session.setData(data);
    const fire = (type: string, x = 400, y = 300, init: MouseEventInit = {}) =>
      canvas.dispatchEvent(new MouseEvent(type, { bubbles: true, cancelable: true, clientX: x, clientY: y, button: 0, ...init }));
    return { session, calls, controls, scene, canvas, fire, mount };
  };

  afterEach(() => {
    sessions.forEach(s => s.dispose());
    sessions = [];
    document.body.innerHTML = '';
  });

  describe('LandscapeSession', () => {
    it('a drag on the terrain sculpts it, holds the orbit controls and commits one stroke on release', async () => {
      const { calls, controls, fire } = setup(settings());
      fire('pointerdown');
      expect(controls.enabled).toBe(false);
      fire('pointermove', 405, 300);
      fire('pointerup');
      expect(controls.enabled).toBe(true);
      await vi.waitFor(() => expect(calls.commit).toHaveBeenCalledTimes(1));
      const change = calls.commit.mock.calls[0][0];
      expect(change.kind).toBe('heights');
      if (change.kind !== 'heights') return;
      expect(change.heights[centre]).toBeGreaterThan(0);
      expect(change.heights[centre] % 8).toBe(0);
      expect(change.heights[0]).toBe(0);
    });

    it('does nothing while landscape mode is off and leaves the event for the orbit controls', () => {
      const { calls, controls, fire } = setup(settings({ active: false }));
      const outer = vi.fn();
      document.body.addEventListener('pointerdown', outer);
      fire('pointerdown');
      fire('pointerup');
      expect(controls.enabled).toBe(true);
      expect(calls.commit).not.toHaveBeenCalled();
      expect(outer).toHaveBeenCalledTimes(1);
      document.body.removeEventListener('pointerdown', outer);
    });

    it('keeps the click away from reference selection during a stroke and lets a miss through', () => {
      const { fire } = setup(settings());
      const outer = vi.fn();
      document.body.addEventListener('pointerdown', outer);
      document.body.addEventListener('pointerup', outer);
      fire('pointerdown');
      fire('pointerup');
      expect(outer).not.toHaveBeenCalled();
      fire('pointerdown', 5, 5);
      expect(outer).toHaveBeenCalledTimes(1);
      document.body.removeEventListener('pointerdown', outer);
      document.body.removeEventListener('pointerup', outer);
    });

    it('alt drag orbits instead of painting', () => {
      const { calls, fire } = setup(settings());
      fire('pointerdown', 400, 300, { altKey: true });
      fire('pointerup', 400, 300, { altKey: true });
      expect(calls.commit).not.toHaveBeenCalled();
    });

    it('paints a texture layer through the paint commit and reports the slot count', async () => {
      const { calls, fire } = setup(settings({ tool: 'texture', texture: { key: 'B', name: 'TexB' } }));
      fire('pointerdown');
      fire('pointerup');
      await vi.waitFor(() => expect(calls.commit).toHaveBeenCalledTimes(1));
      const change = calls.commit.mock.calls[0][0];
      expect(change.kind).toBe('paint');
      if (change.kind !== 'paint') return;
      expect(change.payload.colors).toBeUndefined();
      const layers = change.payload.layers ?? [];
      expect(layers.some(layer => layer.texture === 'B' && !layer.base)).toBe(true);
      expect(layers.find(layer => layer.texture === 'B')?.alpha).toHaveLength(ALPHA_CELLS);
      const lastSlots = calls.slots.mock.calls.at(-1)?.[0];
      expect(lastSlots?.[0].used).toBe(2);
    });

    it('needs a picked texture and refuses paint tools on a cell without paint data', () => {
      const noTexture = setup(settings({ tool: 'texture' }));
      noTexture.fire('pointerdown');
      expect(noTexture.calls.notify).toHaveBeenCalledWith('Pick a landscape texture first.');
      const noPaint = setup(settings({ tool: 'color' }), async () => null, landData(null));
      noPaint.fire('pointerdown');
      expect(noPaint.calls.notify).toHaveBeenCalledWith('This cell has no paint data to edit.');
    });

    it('rolls the stroke back and reports the failure when the save is refused', async () => {
      const { calls, fire } = setup(
        settings({ tool: 'color', color: [0, 0, 0], brush: { radius: 300, falloff: 0, strength: 0.5 } }),
        async () => 'No patch plugin chosen.');
      fire('pointerdown');
      fire('pointerup');
      await vi.waitFor(() => expect(calls.notify).toHaveBeenCalledWith('No patch plugin chosen.'));
      fire('pointerdown');
      fire('pointerup');
      await vi.waitFor(() => expect(calls.commit).toHaveBeenCalledTimes(2));
      const second = calls.commit.mock.calls[1][0];
      if (second.kind !== 'paint') throw new Error('expected a paint change');
      expect(second.payload.colors?.[centre * 3]).toBe(128);
      expect(second.payload.colors?.[0]).toBe(255);
    });

    it('H toggles landscape mode except while typing in a field or in an inactive pane', () => {
      const { calls } = setup(settings());
      window.dispatchEvent(new KeyboardEvent('keydown', { key: 'h' }));
      expect(calls.toggle).toHaveBeenCalledTimes(1);
      window.dispatchEvent(new KeyboardEvent('keydown', { key: 'h', ctrlKey: true }));
      const input = document.createElement('input');
      document.body.appendChild(input);
      input.dispatchEvent(new KeyboardEvent('keydown', { key: 'h', bubbles: true }));
      expect(calls.toggle).toHaveBeenCalledTimes(1);
    });

    it('draws the real diffuse texture once it loads and asks for each texture only once', async () => {
      const { session, scene, calls } = setup(settings());
      const texture = new THREE.Texture();
      const load = vi.fn(async () => texture);
      (calls as LandscapeCallbacks).texture = load;
      const passCount = () => {
        let count = 0;
        scene.traverse(object => { if (object instanceof THREE.Mesh && (object.material as THREE.MeshLambertMaterial).map === texture) count += 1; });
        return count;
      };
      session.setData(landData());
      expect(passCount()).toBe(0);
      await vi.waitFor(() => expect(passCount()).toBe(1));
      expect(load).toHaveBeenCalledTimes(1);
      expect(load).toHaveBeenCalledWith('A');
      session.setData(landData());
      expect(passCount()).toBe(1);
      expect(load).toHaveBeenCalledTimes(1);
    });

    it('keeps the tinted terrain when a texture fails to load', async () => {
      const { session, scene, calls } = setup(settings());
      (calls as LandscapeCallbacks).texture = async () => null;
      session.setData(landData());
      await Promise.resolve();
      await Promise.resolve();
      let textured = 0;
      scene.traverse(object => { if (object instanceof THREE.Mesh && (object.material as THREE.MeshLambertMaterial).map) textured += 1; });
      expect(textured).toBe(0);
    });

    it('removes its mesh and listeners on dispose', () => {
      const { session, scene, calls, fire, controls } = setup(settings());
      expect(scene.children.length).toBe(2);
      session.dispose();
      expect(scene.children.length).toBe(0);
      fire('pointerdown');
      expect(controls.enabled).toBe(true);
      expect(calls.commit).not.toHaveBeenCalled();
    });
  });
});

describe('landTextures', () => {
  const sources = (over: Partial<LandTextureSources> = {}): LandTextureSources => ({
    diffuse: vi.fn(async () => 'Landscape\\Dirt_d.dds'),
    url: vi.fn(async () => 'data:image/png;base64,AA'),
    decode: vi.fn(async () => new THREE.Texture()),
    ...over,
  });

  describe('createLandTextureLoader', () => {
    it('resolves the diffuse path, fetches it through the cell texture path and decodes it once per texture', async () => {
      const s = sources();
      const loader = createLandTextureLoader(s);
      const [a, b] = await Promise.all([loader.load('000810:Base.esm'), loader.load('000810:Base.esm')]);
      expect(a).toBeInstanceOf(THREE.Texture);
      expect(b).toBe(a);
      expect(s.diffuse).toHaveBeenCalledTimes(1);
      expect(s.url).toHaveBeenCalledWith('Landscape\\Dirt_d.dds');
      expect(s.decode).toHaveBeenCalledWith('data:image/png;base64,AA');
    });

    it('answers null when there is no diffuse path, no pixels or a decode failure', async () => {
      expect(await createLandTextureLoader(sources({ diffuse: async () => '' })).load('k')).toBeNull();
      expect(await createLandTextureLoader(sources({ url: async () => '' })).load('k')).toBeNull();
      expect(await createLandTextureLoader(sources({ decode: async () => { throw new Error('bad'); } })).load('k')).toBeNull();
    });

    it('disposes loaded textures and drops one that finishes after dispose', async () => {
      const early = new THREE.Texture();
      const dispose = vi.spyOn(early, 'dispose');
      const loader = createLandTextureLoader(sources({ decode: async () => early }));
      await loader.load('a');
      loader.dispose();
      expect(dispose).toHaveBeenCalledTimes(1);

      const late = new THREE.Texture();
      const lateDispose = vi.spyOn(late, 'dispose');
      let release: () => void = () => undefined;
      const slow = createLandTextureLoader(sources({ decode: () => new Promise(resolve => { release = () => resolve(late); }) }));
      const pending = slow.load('b');
      await vi.waitFor(() => expect(release).not.toBe(undefined));
      await new Promise(resolve => setTimeout(resolve, 0));
      slow.dispose();
      release();
      expect(await pending).toBeNull();
      expect(lateDispose).toHaveBeenCalledTimes(1);
    });
  });

  describe('landTextureSources', () => {
    it('reads the diffuse path from the host reply and tolerates a host without the method', async () => {
      const withHost = landTextureSources({ GetLandTextureDiffuse: async () => JSON.stringify({ texture: 'k', diffuse: 'a\\b_d.dds' }) });
      expect(await withHost.diffuse('k')).toBe('a\\b_d.dds');
      expect(await landTextureSources(null).diffuse('k')).toBe('');
      expect(await landTextureSources({ GetLandTextureDiffuse: async () => JSON.stringify({ diffuse: 7 }) }).diffuse('k')).toBe('');
    });
  });

  const alpha = (value: number): number[] => new Array<number>(ALPHA_CELLS).fill(value);
  const layer = (over: Partial<LandLayer>): LandLayer => ({ base: false, quadrant: 0, layer: 0, texture: 'A', textureName: 'A', alpha: null, ...over });

  describe('terrain texture passes', () => {
    it('limits a quadrant pass to its own 16x16 quads', () => {
      const indices = quadrantIndices(3);
      expect(indices).toHaveLength(16 * 16 * 6);
      expect(Math.min(...indices)).toBe(16 * 33 + 16);
      expect(Math.max(...indices)).toBe(32 * 33 + 32);
    });

    it('carries the layer alpha at the quadrant vertices and the vertex colour in rgb', () => {
      const grid = alpha(0);
      grid[17 * 2 + 3] = 0.25;
      const colors = new Array<number>(LAND_VERTICES * 3).fill(51);
      const out = passColors(1, colors, grid);
      const vertex = 2 * 33 + (16 + 3);
      expect(out[vertex * 4 + 3]).toBeCloseTo(0.25);
      expect(out[vertex * 4]).toBeCloseTo(0.2);
      expect(out[3]).toBe(0);
      expect(passColors(1, colors, null)[vertex * 4 + 3]).toBe(1);
    });

    it('draws an opaque base pass and ordered blended passes only for textures that have loaded', () => {
      const terrain = buildTerrainMesh({ x: 0, y: 0 }, new THREE.Vector3(), new Array<number>(LAND_VERTICES).fill(0), new Array<number>(LAND_VERTICES * 3).fill(1));
      const colors = new Array<number>(LAND_VERTICES * 3).fill(255);
      const layers = [
        layer({ base: true, layer: 65535, texture: 'A' }),
        layer({ layer: 1, texture: 'C', alpha: alpha(1) }),
        layer({ layer: 0, texture: 'B', alpha: alpha(0.5) }),
        layer({ quadrant: 2, base: true, layer: 65535, texture: 'Z' }),
      ];
      const textures = new Map([['A', new THREE.Texture()], ['B', new THREE.Texture()]]);
      terrain.update(new Array<number>(LAND_VERTICES).fill(0), colors, { layers, colors }, textures);
      const passes = terrain.root.children.filter(child => child !== terrain.mesh) as THREE.Mesh[];
      expect(passes).toHaveLength(2);
      const [base, blended] = passes.map(pass => pass.material as THREE.MeshLambertMaterial);
      expect(base.map).toBe(textures.get('A'));
      expect(base.transparent).toBe(false);
      expect(blended.map).toBe(textures.get('B'));
      expect(blended.transparent).toBe(true);
      expect(blended.depthWrite).toBe(false);

      textures.set('C', new THREE.Texture());
      terrain.update(new Array<number>(LAND_VERTICES).fill(0), colors, { layers, colors }, textures);
      const next = terrain.root.children.filter(child => child !== terrain.mesh) as THREE.Mesh[];
      expect(next.map(pass => (pass.material as THREE.MeshLambertMaterial).map)).toEqual([
        textures.get('A'), textures.get('B'), textures.get('C')]);
      expect(next.map(pass => pass.renderOrder)).toEqual([0, 1, 2]);
      terrain.update(new Array<number>(LAND_VERTICES).fill(0), colors);
      expect(terrain.root.children).toEqual([terrain.mesh]);
      terrain.dispose();
    });
  });
});
