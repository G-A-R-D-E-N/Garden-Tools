import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import RegionEditor from './RegionEditor';
import RegionMap from './RegionMap';
import { entryForSave, entryProblem, newEntry, newObject, parseRegionList, type Region, type RegionEntry } from './regionModel';
import { CELL_SIZE, areaProblem, colorHex, emptyExtent, fitView, gridLines, growExtent, insertVertex, moveVertex, nearestEdge, nearestVertex, parseColorHex, pointInPolygon, removeVertex, squareAround, toScreen, toWorld, type Point } from './regionGeometry';

describe('RegionEditor', () => {
  const region = (over: Partial<Region> = {}): Region => ({
    formKey: '000820:Base.esm',
    editorId: 'TestRegion',
    mapColor: [9, 8, 7],
    worldspace: '000800:Base.esm',
    areas: [{ edgeFalloff: 64, points: [[0, 0], [4096, 0], [4096, 4096]], anam: null }],
    entries: [{
      source: 0, type: 3, override: 0, priority: 40, music: null, mapName: null, objects: [], grasses: [],
      weathers: [{ weather: '000810:Base.esm', chance: 40, global: null }], sounds: [], lodMultiplier: null, occlusion: null,
    }],
    ...over,
  });

  const reply = (regions: Region[]) => JSON.stringify({ worldspace: '000800:Base.esm', regions, unreadable: [] });

  const mount = (regions: Region[], onSet = vi.fn(async () => null as string | null), onCreate = vi.fn(async () => null as string | null)) => {
    const load = vi.fn(async () => reply(regions));
    render(<RegionEditor worldspace="000800:Base.esm" load={load} onSet={onSet} onCreate={onCreate} />);
    return { load, onSet, onCreate };
  };

  afterEach(cleanup);

  describe('RegionEditor', () => {
    it('lists the worldspace regions and draws their areas on the grid', async () => {
      mount([region()]);
      expect(await screen.findByRole('option', { name: /TestRegion/ })).toBeTruthy();
      expect(document.querySelectorAll('polygon.region-area')).toHaveLength(1);
    });

    it('says so when the worldspace has no regions', async () => {
      mount([]);
      expect(await screen.findByText('This worldspace has no regions yet.')).toBeTruthy();
    });

    it('adds an area as one block write and reloads (regression: area edits must not rewrite entries)', async () => {
      const { onSet, load } = mount([region()]);
      fireEvent.click(await screen.findByRole('option', { name: /TestRegion/ }));
      fireEvent.click(screen.getByRole('button', { name: 'Add area' }));
      await waitFor(() => expect(onSet).toHaveBeenCalledTimes(1));
      const [key, changes] = onSet.mock.calls[0] as unknown as [string, { areas: { points: number[][] }[]; entries?: unknown }];
      expect(key).toBe('000820:Base.esm');
      expect(Object.keys(changes)).toEqual(['areas']);
      expect(changes.areas).toHaveLength(2);
      expect(changes.areas[1].points).toHaveLength(4);
      await waitFor(() => expect(load).toHaveBeenCalledTimes(2));
    });

    it('does not save when a vertex is clicked without moving it', () => {
      const r = region();
      const onCommit = vi.fn();
      render(<RegionMap regions={[r]} selectedKey={r.formKey} areas={r.areas} onSelect={vi.fn()} onPreview={vi.fn()} onCommit={onCommit} />);
      const svg = document.querySelector('svg.region-map') as SVGSVGElement;
      const [, , width, height] = svg.getAttribute('viewBox')!.split(' ').map(Number);
      svg.getBoundingClientRect = () => ({ left: 0, top: 0, width, height }) as DOMRect;
      svg.setPointerCapture = () => {};
      const view = fitView(growExtent(emptyExtent(), r.areas[0].points), width, height);
      const [x, y] = toScreen(view, ...r.areas[0].points[1]);
      fireEvent.pointerDown(svg, { button: 0, clientX: x, clientY: y, pointerId: 1 });
      fireEvent.pointerUp(svg, { clientX: x, clientY: y, pointerId: 1 });
      expect(onCommit).not.toHaveBeenCalled();
      fireEvent.pointerDown(svg, { button: 0, clientX: x, clientY: y, pointerId: 1 });
      fireEvent.pointerMove(svg, { clientX: x + 40, clientY: y, pointerId: 1 });
      fireEvent.pointerUp(svg, { clientX: x + 40, clientY: y, pointerId: 1 });
      expect(onCommit).toHaveBeenCalledTimes(1);
    });

    it('removes an area and sets the edge fall-off through the area block', async () => {
      const { onSet } = mount([region()]);
      fireEvent.click(await screen.findByRole('option', { name: /TestRegion/ }));
      const falloff = screen.getByLabelText('Edge fall-off');
      fireEvent.change(falloff, { target: { value: '200' } });
      fireEvent.blur(falloff);
      await waitFor(() => expect(onSet).toHaveBeenCalledTimes(1));
      expect((onSet.mock.calls[0] as unknown[])[1]).toMatchObject({ areas: [{ edgeFalloff: 200 }] });
      fireEvent.click(screen.getByRole('button', { name: 'Remove area' }));
      await waitFor(() => expect(onSet).toHaveBeenCalledTimes(2));
      expect((onSet.mock.calls[1] as unknown[])[1]).toEqual({ areas: [] });
    });

    it('keeps the edited values on screen until the reload lands (regression: stale detail remount)', async () => {
      const edited = region({ areas: [{ edgeFalloff: 200, points: [[0, 0], [4096, 0], [4096, 4096]], anam: null }] });
      let release: (raw: string) => void = () => {};
      const load = vi.fn()
        .mockResolvedValueOnce(reply([region()]))
        .mockReturnValueOnce(new Promise<string>(resolve => { release = resolve; }));
      render(<RegionEditor worldspace="000800:Base.esm" load={load} onSet={async () => null} onCreate={async () => null} />);
      fireEvent.click(await screen.findByRole('option', { name: /TestRegion/ }));
      const falloff = screen.getByLabelText('Edge fall-off') as HTMLInputElement;
      fireEvent.change(falloff, { target: { value: '200' } });
      fireEvent.blur(falloff);
      await waitFor(() => expect(load).toHaveBeenCalledTimes(2));
      expect((screen.getByLabelText('Edge fall-off') as HTMLInputElement).value).toBe('200');
      release(reply([edited]));
      await waitFor(() => expect((screen.getByLabelText('Edge fall-off') as HTMLInputElement).value).toBe('200'));
    });

    it('reloads when the parent signals an undo or redo, so a later save starts from the undone state', async () => {
      const edited = region({ areas: [{ edgeFalloff: 200, points: [[0, 0], [4096, 0], [4096, 4096]], anam: null }] });
      const load = vi.fn().mockResolvedValueOnce(reply([edited])).mockResolvedValue(reply([region()]));
      const onSet = vi.fn(async () => null as string | null);
      const props = { worldspace: '000800:Base.esm', load, onSet, onCreate: async () => null };
      const { rerender } = render(<RegionEditor {...props} reloadKey={0} />);
      fireEvent.click(await screen.findByRole('option', { name: /TestRegion/ }));
      expect((screen.getByLabelText('Edge fall-off') as HTMLInputElement).value).toBe('200');
      rerender(<RegionEditor {...props} reloadKey={1} />);
      await waitFor(() => expect((screen.getByLabelText('Edge fall-off') as HTMLInputElement).value).toBe('64'));
      expect(load).toHaveBeenCalledTimes(2);
      fireEvent.click(screen.getByRole('button', { name: 'Add area' }));
      await waitFor(() => expect(onSet).toHaveBeenCalledTimes(1));
      expect((onSet.mock.calls[0] as unknown[])[1]).toMatchObject({ areas: [{ edgeFalloff: 64 }, {}] });
    });

    it('saves edited weather entries keeping the source index and without touching areas', async () => {
      const { onSet } = mount([region()]);
      fireEvent.click(await screen.findByRole('option', { name: /TestRegion/ }));
      const chance = screen.getByLabelText('Chance');
      fireEvent.change(chance, { target: { value: '75' } });
      fireEvent.blur(chance);
      fireEvent.click(screen.getByRole('button', { name: 'Save entries' }));
      await waitFor(() => expect(onSet).toHaveBeenCalledTimes(1));
      const changes = (onSet.mock.calls[0] as unknown[])[1] as { entries: { source: number; weathers: { chance: number }[] }[] };
      expect(Object.keys(changes)).toEqual(['entries']);
      expect(changes.entries[0].source).toBe(0);
      expect(changes.entries[0].weathers[0].chance).toBe(75);
    });

    it('renumbers parent indexes when a region object is removed', async () => {
      const object = (name: string, parentIndex: number) => ({ ...newObject(), object: name, parentIndex });
      const objects = [object('a', 0xffff), object('b', 0), object('c', 1), object('d', 2), object('e', 0)];
      const { onSet } = mount([region({ entries: [{ ...newEntry(2), source: 0, objects }] })]);
      fireEvent.click(await screen.findByRole('option', { name: /TestRegion/ }));
      fireEvent.click(screen.getAllByRole('button', { name: 'Remove' })[1]);
      fireEvent.click(screen.getByRole('button', { name: 'Save entries' }));
      await waitFor(() => expect(onSet).toHaveBeenCalledTimes(1));
      const changes = (onSet.mock.calls[0] as unknown[])[1] as { entries: RegionEntry[] };
      expect(changes.entries[0].objects.map(o => [o.object, o.parentIndex])).toEqual([['a', 0xffff], ['c', 0xffff], ['d', 1], ['e', 0]]);
    });

    it('refuses to save a weather row with no weather and shows why', async () => {
      const { onSet } = mount([region()]);
      fireEvent.click(await screen.findByRole('option', { name: /TestRegion/ }));
      fireEvent.click(screen.getByRole('button', { name: 'Add weather' }));
      fireEvent.click(screen.getByRole('button', { name: 'Save entries' }));
      expect(await screen.findByText('Every weather row needs a weather FormKey.')).toBeTruthy();
      expect(onSet).not.toHaveBeenCalled();
    });

    it('adds only entry types the region does not have yet', async () => {
      mount([region()]);
      fireEvent.click(await screen.findByRole('option', { name: /TestRegion/ }));
      const select = screen.getByLabelText('New entry type') as HTMLSelectElement;
      expect(Array.from(select.options).map(o => o.text)).not.toContain('Weather');
      fireEvent.change(select, { target: { value: '7' } });
      fireEvent.click(screen.getByRole('button', { name: 'Add entry' }));
      expect(await screen.findByRole('button', { name: 'Add sound' })).toBeTruthy();
    });

    it('warns that a localized map name needs a localized patch', async () => {
      const [entry] = region().entries;
      mount([region({ entries: [{ ...entry, type: 4, weathers: [], mapName: { stringId: 7 } }] })]);
      fireEvent.click(await screen.findByRole('option', { name: /TestRegion/ }));
      expect(screen.getByText(/string ID 7; it can only be saved into a localized patch/)).toBeTruthy();
    });

    it('creates a region from an editor ID and reports a backend failure', async () => {
      const onCreate = vi.fn(async () => 'No patch plugin chosen.' as string | null);
      mount([], vi.fn(async () => null), onCreate);
      await screen.findByText('This worldspace has no regions yet.');
      fireEvent.click(screen.getByRole('button', { name: 'New region' }));
      expect(await screen.findByText('Give the new region an editor ID.')).toBeTruthy();
      fireEvent.change(screen.getByLabelText('New region editor ID'), { target: { value: 'WastelandRegion' } });
      fireEvent.click(screen.getByRole('button', { name: 'New region' }));
      await waitFor(() => expect(onCreate).toHaveBeenCalledWith('WastelandRegion'));
      expect(await screen.findByText('No patch plugin chosen.')).toBeTruthy();
    });

    it('shows a load failure instead of throwing', async () => {
      render(<RegionEditor worldspace="w" load={() => { throw new Error('backend too old'); }} onSet={async () => null} onCreate={async () => null} />);
      expect(await screen.findByText('backend too old')).toBeTruthy();
    });
  });
});

describe('regionGeometry', () => {
  const square: Point[] = [[0, 0], [100, 0], [100, 100], [0, 100]];

  describe('region map geometry', () => {
    it('maps world to screen with north up and back again', () => {
      const view = fitView({ minX: 0, minY: 0, maxX: 1000, maxY: 1000 }, 224, 224, 12);
      expect(view.scale).toBeCloseTo(0.2);
      expect(toScreen(view, 0, 1000)).toEqual([12, 12]);
      const [wx, wy] = toWorld(view, ...toScreen(view, 250, 750));
      expect(wx).toBeCloseTo(250);
      expect(wy).toBeCloseTo(750);
    });

    it('falls back to a default window when the extent is empty or flat', () => {
      expect(fitView(emptyExtent(), 100, 100).scale).toBeGreaterThan(0);
      expect(fitView({ minX: 5, minY: 5, maxX: 5, maxY: 5 }, 100, 100).extent.maxX).toBe(CELL_SIZE * 4);
    });

    it('grows the extent over finite points only', () => {
      const extent = growExtent(emptyExtent(), [[-5, 2], [Number.NaN, 9], [10, 20]]);
      expect(extent).toEqual({ minX: -5, minY: 2, maxX: 10, maxY: 20 });
    });

    it('draws grid lines on cell borders and thins them for huge extents', () => {
      const { xs, ys } = gridLines({ minX: -100, minY: 0, maxX: CELL_SIZE * 2 + 1, maxY: 10 });
      expect(xs).toEqual([0, CELL_SIZE, CELL_SIZE * 2]);
      expect(ys).toEqual([0]);
      const wide = gridLines({ minX: 0, minY: 0, maxX: CELL_SIZE * 1000, maxY: 1 });
      expect(wide.xs.length).toBeLessThanOrEqual(81);
      expect(wide.xs[1]).toBeGreaterThan(CELL_SIZE);
    });

    it('uses the even-odd rule with edges counted inside, like regions_at', () => {
      expect(pointInPolygon(square, 50, 50)).toBe(true);
      expect(pointInPolygon(square, 100, 50)).toBe(true);
      expect(pointInPolygon(square, 101, 50)).toBe(false);
      expect(pointInPolygon([[0, 0], [1, 1]], 0, 0)).toBe(false);
      const concave: Point[] = [[0, 0], [10, 0], [10, 10], [5, 3], [0, 10]];
      expect(pointInPolygon(concave, 5, 8)).toBe(false);
      expect(pointInPolygon(concave, 5, 1)).toBe(true);
    });

    it('picks the nearest vertex inside the pixel radius and the nearest edge to insert on', () => {
      const view = fitView({ minX: 0, minY: 0, maxX: 100, maxY: 100 }, 124, 124, 12);
      const [sx, sy] = toScreen(view, 100, 100);
      expect(nearestVertex(view, square, sx + 3, sy - 2, 8)).toBe(2);
      expect(nearestVertex(view, square, sx + 30, sy, 8)).toBeNull();
      const [mx, my] = toScreen(view, 50, 0);
      const hit = nearestEdge(view, square, mx, my - 2, 6);
      expect(hit?.after).toBe(0);
      expect(hit?.point[0]).toBeCloseTo(50, 0);
      expect(hit?.point[1]).toBeCloseTo(0, 0);
      expect(nearestEdge(view, square, mx, my - 60, 6)).toBeNull();
    });

    it('moves, inserts and removes vertices without mutating or dropping below three', () => {
      expect(moveVertex(square, 1, [5, 5])[1]).toEqual([5, 5]);
      expect(square[1]).toEqual([100, 0]);
      expect(insertVertex(square, 3, [0, 50])).toHaveLength(5);
      expect(insertVertex(square, 0, [50, 0])[1]).toEqual([50, 0]);
      expect(removeVertex(square, 0)).toHaveLength(3);
      expect(removeVertex(removeVertex(square, 0), 0)).toHaveLength(3);
    });

    it('reports the same area problems the writer refuses', () => {
      expect(areaProblem(square)).toBeNull();
      expect(areaProblem([[0, 0], [1, 1]])).toMatch(/at least 3/);
      expect(areaProblem([[0, 0], [1, 1], [Number.NaN, 2]])).toMatch(/finite/);
      expect(squareAround([10, 10], 100)).toEqual([[-40, -40], [60, -40], [60, 60], [-40, 60]]);
    });

    it('round trips map colours through hex', () => {
      expect(colorHex([1, 2, 255])).toBe('#0102ff');
      expect(parseColorHex('#0102FF')).toEqual([1, 2, 255]);
      expect(parseColorHex('red')).toBeNull();
    });
  });

  describe('region model', () => {
    it('rejects replies that are not region lists', () => {
      expect(() => parseRegionList('{}')).toThrow(/unexpected regions reply/);
      expect(() => parseRegionList('{"regions":[{"formKey":1}]}')).toThrow(/unexpected region/);
      const list = parseRegionList('{"worldspace":"000800:A.esm","regions":[],"unreadable":[{"formKey":"1","error":"x"}]}');
      expect(list.unreadable).toHaveLength(1);
    });

    it('flags blank link rows before saving and trims links when saving', () => {
      const entry = newEntry(3);
      entry.weathers.push({ weather: '  ', chance: 5, global: ' ' });
      expect(entryProblem(entry)).toMatch(/weather FormKey/);
      entry.weathers[0].weather = ' 000810:Base.esm ';
      expect(entryProblem(entry)).toBeNull();
      expect(entryForSave(entry).weathers[0]).toEqual({ weather: '000810:Base.esm', chance: 5, global: null });
    });
  });
});
