import { describe, expect, it, vi, afterEach } from 'vitest';
import * as THREE from 'three';
import { type CellHost } from '../../../core/backend';
import { checkNavmesh, isMasterNavmesh, listNavmeshes, loadNavmesh, problemSummary, runNavmeshAction, saveGeometry } from './navmeshApi';
import {
  NAV_COLOURS, NAV_FLAG_COVER_EDGE, NAV_FLAG_DELETED, NAV_FLAG_DOOR, NAV_FLAG_EXTRA_EDGE, NAV_FLAG_PREFERRED, NAV_FLAG_VISITED,
  NAV_MAX_TRIANGLES, addVertex, coverTarget, deleteTriangles, deleteVertices, edgeNeighbour, flipEdge, geometryPayload,
  edgeSlot, hasCover, isBadTriangle, isBoundaryEdge, makeTriangle, moveVertices, setVertices, togglePreferred, triangleColour,
  type NavModel, type NavVertex,
} from './navmeshModel';
import { buildBuffers, EMPTY_SELECTION } from './navmeshBuffers';
import { nearestPoint, nearestSegment, nearestTriangle, rayPlaneZ, rayTriangle } from './navmeshPick';
import { act, cleanup, fireEvent, render, renderHook, screen, waitFor } from '@testing-library/react';
import type { ReactElement } from 'react';
import useNavmeshEditor, { type NavmeshController } from './useNavmeshEditor';

describe('navmeshApi', () => {
  const host = (over: Partial<CellHost>): CellHost => over as CellHost;

  describe('navmesh api', () => {
    it('lists the navmeshes of a cell', async () => {
      const GetNavmeshInfo = vi.fn(async () => JSON.stringify({
        navmeshes: [{ formKey: '000801:Fallout4.esm', persistent: false, vertexCount: 3, triangleCount: 1 }],
      }));
      const rows = await listNavmeshes(host({ GetNavmeshInfo }), '000800:Fallout4.esm');
      expect(rows).toEqual([{ formKey: '000801:Fallout4.esm', persistent: false, vertexCount: 3, triangleCount: 1, error: undefined }]);
    });

    it('surfaces a backend error reply', async () => {
      const GetNavmeshInfo = vi.fn(async () => JSON.stringify({ error: 'Cell not found: x' }));
      await expect(listNavmeshes(host({ GetNavmeshInfo }), 'x')).rejects.toThrow('Cell not found: x');
    });

    it('reads every page of vertices and triangles', async () => {
      const vertices = Array.from({ length: 2500 }, (_, i) => ({ index: i, x: i, y: 0, z: 1 }));
      const GetNavmeshVertices = vi.fn(async (_k: string, offset: number, limit: number) => JSON.stringify({
        total: 2500, offset, items: vertices.slice(offset, offset + limit),
      }));
      const GetNavmeshTriangles = vi.fn(async () => JSON.stringify({
        total: 1, offset: 0, items: [{ index: 0, vertices: [0, 1, 2], flags: 0x40, clearance: 2, traversal: 1 }],
      }));
      const model = await loadNavmesh(host({ GetNavmeshVertices, GetNavmeshTriangles }), '000801:A.esm');
      expect(GetNavmeshVertices).toHaveBeenCalledTimes(2);
      expect(model.vertices).toHaveLength(2500);
      expect(model.vertices[2499]).toEqual([2499, 0, 1]);
      expect(model.triangles[0]).toEqual({ v: [0, 1, 2], flags: 0x40, clearance: 2, traversal: 1 });
    });

    it('reads an empty navmesh without looping', async () => {
      const empty = vi.fn(async () => JSON.stringify({ total: 0, offset: 0, items: [] }));
      const model = await loadNavmesh(host({ GetNavmeshVertices: empty, GetNavmeshTriangles: empty }), 'k:a');
      expect(model).toEqual({ vertices: [], triangles: [] });
      expect(empty).toHaveBeenCalledTimes(2);
    });

    it('parses check rows', async () => {
      const CheckNavmesh = vi.fn(async () => JSON.stringify([
        { Code: 'NavmeshInverted', Severity: 'critical', Description: 'x', triangle: 4, edge: -1, count: 1 },
        { Code: 'NavmeshIsland', Severity: 'warning', Description: 'y', triangle: 9, edge: -1, count: 3 },
      ]));
      const rows = await checkNavmesh(host({ CheckNavmesh }), 'k:a');
      expect(rows.map(r => r.triangle)).toEqual([4, 9]);
      expect(problemSummary(rows)).toBe('NavmeshInverted x1, NavmeshIsland x1');
      expect(problemSummary([])).toBe('No problems found.');
    });

    it('sends positional arguments with the params as JSON', async () => {
      const SetNavmeshGeometry = vi.fn(async () => JSON.stringify({ plugin: 'P.esp' }));
      await saveGeometry(host({ SetNavmeshGeometry }), 'P.esp', '000800:A.esm', '000801:P.esp', {
        vertices: [[0, 0, 0], [1, 0, 0], [0, 1, 0]],
        triangles: [{ v: [0, 1, 2], flags: NAV_FLAG_VISITED, clearance: 0, traversal: 0 }],
      });
      const [patch, cellKey, nav, json] = SetNavmeshGeometry.mock.calls[0] as unknown as string[];
      expect([patch, cellKey, nav]).toEqual(['P.esp', '000800:A.esm', '000801:P.esp']);
      expect(JSON.parse(json).triangles[0].v).toEqual([0, 1, 2]);
    });

    it('refuses an action the host does not have', async () => {
      await expect(runNavmeshAction(host({}), 'GenerateNavmesh', 'P.esp', 'c', 'n')).rejects.toThrow(/not available/);
    });

    it('appends the edit session to a navmesh write', async () => {
      const CreateNavmesh = vi.fn(async () => JSON.stringify({}));
      await runNavmeshAction(host({ CreateNavmesh }), 'CreateNavmesh', 'P.esp', 'c', '', {}, 7);
      expect(CreateNavmesh).toHaveBeenCalledWith('P.esp', 'c', '', '{}', 7);
    });

    it('treats a navmesh owned by another plugin as a master navmesh', () => {
      expect(isMasterNavmesh('000801:Fallout4.esm', 'Patch.esp')).toBe(true);
      expect(isMasterNavmesh('000801:patch.esp', 'Patch.esp')).toBe(false);
    });
  });
});

describe('navmeshBuffers', () => {
  const model = (flags: number): NavModel => ({
    vertices: [[10, 20, 30], [110, 20, 30], [10, 120, 30]],
    triangles: [{ v: [0, 1, 2], flags, clearance: 0, traversal: 0 }],
  });

  const hex = (c: ArrayLike<number>) => (Math.round(c[0] * 255) << 16) | (Math.round(c[1] * 255) << 8) | Math.round(c[2] * 255);

  describe('navmesh buffers', () => {
    it('offsets positions by the world centre and lifts them above the surface', () => {
      const b = buildBuffers(model(NAV_FLAG_VISITED), EMPTY_SELECTION, [10, 20, 30]);
      expect(Array.from(b.trianglePositions.slice(0, 3))).toEqual([0, 0, 1.5]);
      expect(b.trianglePositions).toHaveLength(9);
      expect(b.edgePositions).toHaveLength(18);
      expect(b.vertexPositions).toHaveLength(9);
    });

    it('colours the triangle by flags', () => {
      expect(hex(buildBuffers(model(NAV_FLAG_VISITED), EMPTY_SELECTION, [0, 0, 0]).triangleColours)).toBe(NAV_COLOURS.normal);
      expect(hex(buildBuffers(model(NAV_FLAG_PREFERRED), EMPTY_SELECTION, [0, 0, 0]).triangleColours)).toBe(NAV_COLOURS.preferred);
      const flipped = model(NAV_FLAG_VISITED);
      flipped.triangles[0].v = [0, 2, 1];
      expect(hex(buildBuffers(flipped, EMPTY_SELECTION, [0, 0, 0]).triangleColours)).toBe(NAV_COLOURS.bad);
    });

    it('lightens selected triangles and marks selected vertices and edge', () => {
      const plain = buildBuffers(model(NAV_FLAG_VISITED), EMPTY_SELECTION, [0, 0, 0]);
      const sel = buildBuffers(model(NAV_FLAG_VISITED), { vertices: [1], triangles: [0], edge: [0, 1] }, [0, 0, 0]);
      expect(sel.triangleColours[0]).toBeGreaterThan(plain.triangleColours[0]);
      expect(hex(sel.vertexColours.slice(3, 6))).toBe(0xff8a00);
      expect(hex(sel.vertexColours.slice(0, 3))).toBe(0xffffff);
      expect(sel.selectedEdge).toHaveLength(6);
      expect(plain.selectedEdge).toHaveLength(0);
    });

    it('draws only the edges that carry cover into the cover buffer', () => {
      expect(buildBuffers(model(NAV_FLAG_VISITED), EMPTY_SELECTION, [0, 0, 0]).coverEdges).toHaveLength(0);
      const b = buildBuffers(model(NAV_FLAG_VISITED | (NAV_FLAG_COVER_EDGE << 2)), EMPTY_SELECTION, [10, 20, 30]);
      expect(Array.from(b.coverEdges)).toEqual([0, 100, 1.5, 0, 0, 1.5]);
    });

    it('skips a triangle that names a missing vertex', () => {
      const m = model(NAV_FLAG_VISITED);
      m.triangles.push({ v: [0, 1, 9], flags: 0, clearance: 0, traversal: 0 });
      expect(buildBuffers(m, EMPTY_SELECTION, [0, 0, 0]).trianglePositions).toHaveLength(9);
    });
  });
});

describe('navmeshPick', () => {
  describe('navmesh picking', () => {
    it('picks the nearest point inside the radius only', () => {
      const pts = [{ x: 0, y: 0 }, { x: 10, y: 0 }, null];
      expect(nearestPoint(pts, { x: 9, y: 1 }, 5)).toBe(1);
      expect(nearestPoint(pts, { x: 50, y: 50 }, 5)).toBeNull();
    });

    it('picks the nearest segment, including its end caps', () => {
      const segs: ([{ x: number; y: number }, { x: number; y: number }] | null)[] = [
        [{ x: 0, y: 0 }, { x: 10, y: 0 }], [{ x: 0, y: 20 }, { x: 10, y: 20 }], null];
      expect(nearestSegment(segs, { x: 5, y: 3 }, 6)).toBe(0);
      expect(nearestSegment(segs, { x: 14, y: 20 }, 6)).toBe(1);
      expect(nearestSegment(segs, { x: 5, y: 10 }, 3)).toBeNull();
    });

    it('intersects a ray with a triangle and rejects a miss or a ray pointing away', () => {
      const a = [0, 0, 0], b = [10, 0, 0], c = [0, 10, 0];
      expect(rayTriangle({ origin: [2, 2, 5], dir: [0, 0, -1] }, a, b, c)).toBeCloseTo(5);
      expect(rayTriangle({ origin: [9, 9, 5], dir: [0, 0, -1] }, a, b, c)).toBeNull();
      expect(rayTriangle({ origin: [2, 2, 5], dir: [0, 0, 1] }, a, b, c)).toBeNull();
    });

    it('picks the closest triangle along the ray', () => {
      const low: [number[], number[], number[]] = [[0, 0, 0], [10, 0, 0], [0, 10, 0]];
      const high: [number[], number[], number[]] = [[0, 0, 3], [10, 0, 3], [0, 10, 3]];
      expect(nearestTriangle([low, high, null], { origin: [2, 2, 9], dir: [0, 0, -1] })).toBe(1);
    });

    it('intersects a ray with a horizontal plane', () => {
      expect(rayPlaneZ({ origin: [0, 0, 10], dir: [1, 0, -1] }, 0)).toEqual([10, 0, 0]);
      expect(rayPlaneZ({ origin: [0, 0, 10], dir: [1, 0, 0] }, 0)).toBeNull();
      expect(rayPlaneZ({ origin: [0, 0, 10], dir: [0, 0, 1] }, 0)).toBeNull();
    });
  });
});

describe('useNavmeshEditor', () => {
  const CELL = '000800:Fallout4.esm';
  const MASTER = '000801:Fallout4.esm';
  const OWN = '000802:Patch.esp';

  function fakeHost(navmeshes: string[]) {
    let list = navmeshes;
    const calls: string[] = [];
    const host = {
      GetNavmeshInfo: vi.fn(async () => JSON.stringify({
        navmeshes: list.map(formKey => ({ formKey, persistent: false, vertexCount: 3, triangleCount: 1 })),
      })),
      GetNavmeshVertices: vi.fn(async () => JSON.stringify({
        total: 3, offset: 0, items: [{ index: 0, x: 0, y: 0, z: 0 }, { index: 1, x: 100, y: 0, z: 0 }, { index: 2, x: 0, y: 100, z: 0 }],
      })),
      GetNavmeshTriangles: vi.fn(async () => JSON.stringify({
        total: 1, offset: 0, items: [{ index: 0, vertices: [0, 1, 2], flags: 0, clearance: 0, traversal: 0 }],
      })),
      CheckNavmesh: vi.fn(async () => JSON.stringify([
        { Code: 'NavmeshIsland', Severity: 'warning', Description: 'Disconnected island', triangle: 0, edge: -1, count: 1 },
      ])),
      CreateNavmesh: vi.fn(async () => { calls.push('CreateNavmesh'); list = [OWN]; return JSON.stringify({ created: OWN }); }),
      GenerateNavmesh: vi.fn(async () => {
        calls.push('GenerateNavmesh');
        return JSON.stringify({ vertices: 9, triangles: 8, soupTriangles: 40, cellSize: 48, modelsWithoutCollision: 0 });
      }),
      SinkNavmesh: vi.fn(async () => { calls.push('SinkNavmesh'); return JSON.stringify({}); }),
      DeleteNavmesh: vi.fn(async () => { calls.push('DeleteNavmesh'); list = []; return JSON.stringify({}); }),
      SetNavmeshGeometry: vi.fn(async () => JSON.stringify({})),
      FinalizeNavmesh: vi.fn(async () => JSON.stringify({ doorsLinked: 1, borderLinks: 2, neighbours: [], naviEntries: 2, naviFailed: 0 })),
      FindNavmeshCover: vi.fn(async () => JSON.stringify({ covers: 5 })),
    };
    return { host: host as unknown as CellHost, raw: host, calls };
  }

  function Harness({ host }: { host: CellHost }) {
    const nav = useNavmeshEditor({
      cell: host, cellKey: CELL, patchPlugin: 'Patch.esp', appendLog: () => {},
      ensurePatch: async () => 'Patch.esp',
      exclusive: run => run(),
      mutate: async (_label, _patch, _from, act) => { try { return await act(host); } catch (e) { return String(e); } },
    });
    return <div>{nav.panel}<span data-testid="active">{String(nav.active)}</span></div>;
  }

  const open = async (host: CellHost) => {
    render(<Harness host={host} />);
    fireEvent.keyDown(window, { key: 'e', ctrlKey: true });
    await waitFor(() => expect(screen.getByTestId('active').textContent).toBe('true'));
  };

  afterEach(cleanup);

  describe('useNavmeshEditor', () => {
    it('toggles with Ctrl+E and loads the cell navmeshes', async () => {
      const { host, raw } = fakeHost([MASTER]);
      await open(host);
      await waitFor(() => expect(screen.getByText(/3 vertices, 1 triangles/)).toBeTruthy());
      expect(raw.GetNavmeshInfo).toHaveBeenCalledWith(CELL);
      fireEvent.keyDown(window, { key: 'e', ctrlKey: true });
      await waitFor(() => expect(screen.getByTestId('active').textContent).toBe('false'));
      expect(screen.queryByRole('region', { name: 'Navmesh editor' })).toBeNull();
    });

    it('sinks a master navmesh and never deletes it', async () => {
      const { host, calls } = fakeHost([MASTER]);
      await open(host);
      const sink = await screen.findByRole('button', { name: 'Sink and disable' });
      expect(screen.queryByRole('button', { name: 'Delete navmesh' })).toBeNull();
      await act(async () => { fireEvent.click(sink); });
      await waitFor(() => expect(calls).toContain('SinkNavmesh'));
      expect(calls).not.toContain('DeleteNavmesh');
    });

    it('asks twice before deleting a navmesh the patch owns', async () => {
      const { host, calls } = fakeHost([OWN]);
      await open(host);
      const del = await screen.findByRole('button', { name: 'Delete navmesh' });
      await act(async () => { fireEvent.click(del); });
      expect(calls).not.toContain('DeleteNavmesh');
      await act(async () => { fireEvent.click(await screen.findByRole('button', { name: 'Confirm delete' })); });
      await waitFor(() => expect(calls).toEqual(['DeleteNavmesh']));
    });

    it('reuses the navmesh it created when generation fails', async () => {
      const { host, calls, raw } = fakeHost([]);
      raw.GenerateNavmesh.mockRejectedValueOnce(new Error('no walkable surface'));
      await open(host);
      await act(async () => { fireEvent.click(await screen.findByRole('button', { name: 'Generate navmesh' })); });
      await waitFor(() => expect(calls).toEqual(['CreateNavmesh']));
      await waitFor(() => expect(screen.getByText(/3 vertices, 1 triangles/)).toBeTruthy());
      await act(async () => { fireEvent.click(await screen.findByRole('button', { name: 'Generate navmesh' })); });
      await waitFor(() => expect(calls).toEqual(['CreateNavmesh', 'GenerateNavmesh']));
      expect(raw.GenerateNavmesh).toHaveBeenCalledTimes(2);
    });

    it('creates a navmesh before generating when the cell has none', async () => {
      const { host, calls, raw } = fakeHost([]);
      await open(host);
      await act(async () => { fireEvent.click(await screen.findByRole('button', { name: 'Generate navmesh' })); });
      await waitFor(() => expect(calls).toEqual(['CreateNavmesh', 'GenerateNavmesh']));
      expect(raw.GenerateNavmesh).toHaveBeenCalledWith('Patch.esp', CELL, OWN,
        JSON.stringify({ cellSize: 48, agentHeight: 128, agentRadius: 35, maxClimb: 24, maxSlope: 45 }));
    });

    it('reports the NAVI entries Finalize wrote and no longer says the row is missing', async () => {
      const { host } = fakeHost([OWN]);
      await open(host);
      await act(async () => { fireEvent.click(await screen.findByRole('button', { name: 'Finalize' })); });
      expect(await screen.findByText(/2 NAVI entries written/)).toBeTruthy();
      expect(screen.queryByText(/NAVI row is not updated/)).toBeNull();
    });

    it('lists the problems found by Check navmesh', async () => {
      const { host } = fakeHost([OWN]);
      await open(host);
      await act(async () => { fireEvent.click(await screen.findByRole('button', { name: 'Check navmesh' })); });
      expect(await screen.findByText(/Disconnected island/)).toBeTruthy();
    });
  });
});

describe('navmeshModel', () => {
  const tri = (v: [number, number, number], flags = NAV_FLAG_VISITED) => ({ v, flags, clearance: 0, traversal: 0 });
  const square = (): NavModel => ({
    vertices: [[0, 0, 0], [100, 0, 0], [100, 100, 0], [0, 100, 0]],
    triangles: [tri([0, 1, 2]), tri([0, 2, 3])],
  });

  describe('navmesh colours', () => {
    it('colours by flags with deleted, bad, preferred and link in that order', () => {
      expect(triangleColour(NAV_FLAG_VISITED, false)).toBe(NAV_COLOURS.normal);
      expect(triangleColour(NAV_FLAG_PREFERRED, false)).toBe(NAV_COLOURS.preferred);
      expect(triangleColour(NAV_FLAG_DOOR, false)).toBe(NAV_COLOURS.link);
      expect(triangleColour(0x1, false)).toBe(NAV_COLOURS.link);
      expect(triangleColour(NAV_FLAG_PREFERRED | NAV_FLAG_DOOR, false)).toBe(NAV_COLOURS.preferred);
      expect(triangleColour(NAV_FLAG_PREFERRED, true)).toBe(NAV_COLOURS.bad);
      expect(triangleColour(NAV_FLAG_DELETED | NAV_FLAG_PREFERRED, true)).toBe(NAV_COLOURS.deleted);
      expect(NAV_FLAG_EXTRA_EDGE).toBe(7);
    });

    it('flags a clockwise triangle and a missing vertex as bad', () => {
      const m = square();
      m.triangles.push(tri([0, 2, 1]), tri([0, 1, 9]));
      expect(isBadTriangle(m, 0)).toBe(false);
      expect(isBadTriangle(m, 2)).toBe(true);
      expect(isBadTriangle(m, 3)).toBe(true);
    });
  });

  describe('navmesh edits', () => {
    it('adds a vertex without touching the source model', () => {
      const m = square();
      const r = addVertex(m, [5, 6, 7]);
      expect(r.model?.vertices).toHaveLength(5);
      expect(r.index).toBe(4);
      expect(m.vertices).toHaveLength(4);
    });

    it('moves and sets vertices', () => {
      const m = moveVertices(square(), [1, 2], [0, 0, 10]);
      expect(m.vertices[1]).toEqual([100, 0, 10]);
      expect(m.vertices[0]).toEqual([0, 0, 0]);
      const s = setVertices(m, new Map<number, NavVertex>([[0, [1, 2, 3]]]));
      expect(s.vertices[0]).toEqual([1, 2, 3]);
    });

    it('makes a triangle counter-clockwise whatever order the vertices were picked in', () => {
      const m = { vertices: square().vertices, triangles: [] };
      const cw = makeTriangle(m, 0, 2, 1);
      expect(cw.model?.triangles[0].v).toEqual([0, 1, 2]);
      expect(cw.model?.triangles[0].flags).toBe(NAV_FLAG_VISITED);
      expect(makeTriangle(m, 0, 1, 2).model?.triangles[0].v).toEqual([0, 1, 2]);
    });

    it('refuses a repeated, collinear, missing or duplicate triangle and the triangle cap', () => {
      const m = square();
      expect(makeTriangle(m, 0, 0, 1).error).toMatch(/three different/);
      expect(makeTriangle(m, 0, 1, 9).error).toMatch(/does not exist/);
      expect(makeTriangle(m, 2, 1, 0).error).toMatch(/already exists/);
      const line: NavModel = { vertices: [[0, 0, 0], [1, 0, 0], [2, 0, 0]], triangles: [] };
      expect(makeTriangle(line, 0, 1, 2).error).toMatch(/in a line/);
      const full: NavModel = { vertices: square().vertices, triangles: Array.from({ length: NAV_MAX_TRIANGLES }, () => tri([0, 1, 2])) };
      expect(makeTriangle(full, 0, 2, 3).error).toMatch(/32767/);
    });

    it('deletes triangles and renumbers vertices when a vertex goes', () => {
      const m = square();
      expect(deleteTriangles(m, [0]).triangles.map(t => t.v)).toEqual([[0, 2, 3]]);
      const d = deleteVertices(m, [1]);
      expect(d.vertices).toHaveLength(3);
      expect(d.triangles.map(t => t.v)).toEqual([[0, 1, 2]]);
      expect(d.vertices[1]).toEqual([100, 100, 0]);
    });

    it('finds the neighbour across an edge by the reverse directed edge', () => {
      const m = square();
      expect(edgeNeighbour(m, 0, 2)).toEqual({ tri: 1, slot: 0 });
      expect(edgeNeighbour(m, 0, 0)).toBeNull();
    });

    it('flips the shared diagonal of a convex quad', () => {
      const r = flipEdge(square(), 0, 2);
      expect(r.model?.triangles.map(t => t.v)).toEqual([[1, 2, 3], [1, 3, 0]]);
      expect(isBadTriangle(r.model as NavModel, 0)).toBe(false);
      expect(isBadTriangle(r.model as NavModel, 1)).toBe(false);
    });

    it('refuses to flip a border edge or a concave quad', () => {
      expect(flipEdge(square(), 0, 0).error).toMatch(/border/);
      const m: NavModel = {
        vertices: [[0, 0, 0], [100, 0, 0], [20, 20, 0], [0, 100, 0]],
        triangles: [tri([0, 1, 2]), tri([0, 2, 3])],
      };
      expect(flipEdge(m, 0, 2).error).toMatch(/convex/);
    });

    it('toggles preferred on all selected triangles, off only when every one has it', () => {
      const m = square();
      const on = togglePreferred(m, [0, 1]);
      expect(on.triangles.every(t => t.flags & NAV_FLAG_PREFERRED)).toBe(true);
      const partial = togglePreferred(on, [0]);
      expect(partial.triangles[0].flags & NAV_FLAG_PREFERRED).toBe(0);
      expect(togglePreferred(partial, [0, 1]).triangles.every(t => t.flags & NAV_FLAG_PREFERRED)).toBe(true);
      expect(on.triangles[0].flags & NAV_FLAG_VISITED).toBe(NAV_FLAG_VISITED);
    });

    it('finds the triangle slot of a directed edge and tells border edges from shared or linked ones', () => {
      const m = square();
      expect(edgeSlot(m, [0, 1])).toEqual({ tri: 0, slot: 0 });
      expect(edgeSlot(m, [1, 0])).toBeNull();
      expect(isBoundaryEdge(m, 0, 0)).toBe(true);
      expect(isBoundaryEdge(m, 0, 2)).toBe(false);
      m.triangles[0].flags |= 0x1;
      expect(isBoundaryEdge(m, 0, 0)).toBe(false);
      expect(isBoundaryEdge(m, 5, 0)).toBe(false);
    });

    it('reads cover from the triangle flags and refuses cover on a shared edge', () => {
      const m = square();
      m.triangles[1].flags |= NAV_FLAG_COVER_EDGE << 1;
      expect(hasCover(m.triangles[1], 1)).toBe(true);
      expect(hasCover(m.triangles[1], 2)).toBe(false);
      expect(coverTarget(m, [2, 3])).toEqual({ tri: 1, slot: 1, covered: true });
      expect(coverTarget(m, [3, 0])).toEqual({ tri: 1, slot: 2, covered: false });
      expect(coverTarget(m, [2, 0])).toMatch(/border edge/);
      expect(coverTarget(m, null)).toMatch(/Select an edge/);
    });

    it('builds the SetNavmeshGeometry payload', () => {
      const p = geometryPayload(square());
      expect(p.vertices).toHaveLength(4);
      expect(p.triangles[0]).toEqual({ v: [0, 1, 2], flags: NAV_FLAG_VISITED, clearance: 0, traversal: 0 });
    });
  });
});

const A = '000800:Nav.esp';
const B = '000801:Nav.esp';

function gatedHost(gate: Promise<void>) {
  const page = (items: unknown[]) => JSON.stringify({ items, total: items.length });
  return {
    GetNavmeshInfo: async () => JSON.stringify({ navmeshes: [{ formKey: A }, { formKey: B }] }),
    GetNavmeshVertices: async (key: string, offset: number) => {
      if (key === A) await gate;
      const x = key === A ? 1 : 2;
      return page(offset ? [] : [{ x, y: 0, z: 0 }, { x, y: 1, z: 0 }, { x: x + 1, y: 0, z: 0 }]);
    },
    GetNavmeshTriangles: async (_key: string, offset: number) => page(offset ? [] : [{ vertices: [0, 1, 2] }]),
  } as unknown as CellHost;
}

function setup(cell: CellHost) {
  const hook = renderHook(() => useNavmeshEditor({
    cell, cellKey: '000900:Nav.esp', patchPlugin: 'Nav.esp', appendLog: () => {},
    ensurePatch: async () => 'Nav.esp', exclusive: async run => run(), mutate: async () => null,
  }));
  const c = () => (hook.result.current.panel as ReactElement<{ c: NavmeshController }> | null)?.props.c;
  return { hook, c };
}

describe('useNavmeshEditor drafts', () => {
  it('keeps the later navmesh when an earlier load finishes last', async () => {
    let open = () => {};
    const { hook, c } = setup(gatedHost(new Promise<void>(r => { open = r; })));
    act(() => { window.dispatchEvent(new KeyboardEvent('keydown', { key: 'e', ctrlKey: true })); });
    await waitFor(() => expect(c()?.current).toBe(A));
    act(() => c()!.choose(B));
    await waitFor(() => expect(c()?.model?.vertices[0][0]).toBe(2));
    await act(async () => { open(); await Promise.resolve(); });
    expect(c()!.current).toBe(B);
    expect(c()!.model?.vertices[0][0]).toBe(2);
    hook.unmount();
  });

  it('refuses to switch navmesh while the draft has unsaved edits', async () => {
    const { hook, c } = setup(gatedHost(Promise.resolve()));
    act(() => { window.dispatchEvent(new KeyboardEvent('keydown', { key: 'e', ctrlKey: true })); });
    await waitFor(() => expect(c()?.model).not.toBeNull());
    act(() => c()!.selectProblem({ Code: '', Severity: '', Description: '', triangle: 0, edge: -1, count: 1 }));
    act(() => c()!.togglePreferredSelection());
    expect(c()!.dirty).toBe(true);
    act(() => c()!.choose(B));
    expect(c()!.current).toBe(A);
    expect(c()!.dirty).toBe(true);
    expect(c()!.message).toMatch(/Save or discard/);
    hook.unmount();
  });
});

describe('useNavmeshEditor cover edges', () => {
  it('marks the selected border edge as cover through SetNavmeshCover and reloads', async () => {
    const SetNavmeshCover = vi.fn(async () => JSON.stringify({ added: 1, removed: 0, updated: 0 }));
    const cell = { ...gatedHost(Promise.resolve()), SetNavmeshCover } as unknown as CellHost;
    const hook = renderHook(() => useNavmeshEditor({
      cell, cellKey: '000900:Nav.esp', patchPlugin: 'Nav.esp', appendLog: () => {},
      ensurePatch: async () => 'Nav.esp', exclusive: async run => run(),
      mutate: async (_l, _p, _f, work) => work(cell),
    }));
    const c = () => (hook.result.current.panel as ReactElement<{ c: NavmeshController }> | null)?.props.c;
    act(() => { window.dispatchEvent(new KeyboardEvent('keydown', { key: 'e', ctrlKey: true })); });
    await waitFor(() => expect(c()?.model).not.toBeNull());
    expect(c()!.selectedCover).toBeNull();
    act(() => c()!.selectProblem({ Code: '', Severity: '', Description: '', triangle: 0, edge: 1, count: 1 }));
    expect(c()!.selection.edge).toEqual([1, 2]);
    expect(c()!.tool).toBe('edge');
    expect(c()!.selectedCover).toBe(false);
    await act(async () => { c()!.toggleCoverSelectedEdge(); });
    await waitFor(() => expect(SetNavmeshCover).toHaveBeenCalledTimes(1));
    expect(SetNavmeshCover).toHaveBeenCalledWith('Nav.esp', '000900:Nav.esp', A,
      JSON.stringify({ edges: [{ triangle: 0, edge: 1, cover: true }] }));
    await waitFor(() => expect(c()!.message).toBe('marked 1 cover edge'));
    hook.unmount();
  });
});

// Regression: the navmesh only loaded and drew inside Ctrl+E edit mode, so a cell's navmesh never showed in the view.
describe('useNavmeshEditor view without edit mode', () => {
  const sceneApi = () => {
    const scene = new THREE.Scene();
    const canvas = document.createElement('canvas');
    return { scene, camera: new THREE.PerspectiveCamera(), canvas, worldCenter: new THREE.Vector3() };
  };
  const overlayOf = (scene: THREE.Scene) => scene.children.find(o => o instanceof THREE.Group) as THREE.Group;

  it('loads and draws the navmesh when shown, keeps the vertex handles and editing to edit mode, and drops a stale cell at once', async () => {
    const info = vi.fn(async () => JSON.stringify({ navmeshes: [{ formKey: A }] }));
    const cell = { ...gatedHost(Promise.resolve()), GetNavmeshInfo: info } as unknown as CellHost;
    let cellKey = '000900:Nav.esp';
    const hook = renderHook(() => useNavmeshEditor({
      cell, cellKey, patchPlugin: 'Nav.esp', appendLog: () => {},
      ensurePatch: async () => 'Nav.esp', exclusive: async run => run(), mutate: async () => null,
    }));
    const api = sceneApi();
    const detach = hook.result.current.onSceneReady(api);
    const overlay = overlayOf(api.scene);
    expect(overlay.visible).toBe(false);

    act(() => hook.result.current.setShown(true));
    await waitFor(() => expect(overlay.visible).toBe(true));
    expect(info).toHaveBeenCalledWith('000900:Nav.esp');
    expect(hook.result.current.active).toBe(false);
    expect(hook.result.current.panel).toBeNull();
    const mesh = overlay.children.find(o => o instanceof THREE.Mesh) as THREE.Mesh;
    expect(mesh.geometry.getAttribute('position').count).toBe(3);
    const points = overlay.children.find(o => o instanceof THREE.Points) as THREE.Points;
    expect(points.visible).toBe(false);

    act(() => { window.dispatchEvent(new KeyboardEvent('keydown', { key: 'e', ctrlKey: true })); });
    await waitFor(() => expect(points.visible).toBe(true));
    act(() => { window.dispatchEvent(new KeyboardEvent('keydown', { key: 'e', ctrlKey: true })); });
    await waitFor(() => expect(points.visible).toBe(false));
    expect(overlay.visible).toBe(true);
    const loads = info.mock.calls.length;

    let release = () => {};
    info.mockImplementationOnce(async () => { await new Promise<void>(r => { release = r; }); return JSON.stringify({ navmeshes: [] }); });
    cellKey = '000901:Nav.esp';
    hook.rerender();
    await waitFor(() => expect(info).toHaveBeenCalledTimes(loads + 1));
    expect(overlay.visible).toBe(false);
    await act(async () => { release(); await Promise.resolve(); });
    expect(overlay.visible).toBe(false);

    act(() => hook.result.current.setShown(false));
    detach();
    expect(api.scene.children).toHaveLength(0);
    hook.unmount();
  });
});

// Regression: pins the overlay's pointer picking (vertex, edge and triangle clicks, vertex drags) and keeps it inert outside edit mode.
describe('navmesh overlay pointer editing', () => {
  const page = (items: unknown[]) => JSON.stringify({ items, total: items.length });
  const host = {
    GetNavmeshInfo: async () => JSON.stringify({ navmeshes: [{ formKey: A }] }),
    GetNavmeshVertices: async (_k: string, offset: number) =>
      page(offset ? [] : [{ x: 0, y: 0, z: 0 }, { x: 100, y: 0, z: 0 }, { x: 0, y: 100, z: 0 }]),
    GetNavmeshTriangles: async (_k: string, offset: number) => page(offset ? [] : [{ vertices: [0, 1, 2] }]),
    SetNavmeshGeometry: async () => '{}',
  } as unknown as CellHost;
  const pointer = (canvas: HTMLElement, type: string, x: number, y: number) =>
    canvas.dispatchEvent(new MouseEvent(type, { clientX: x, clientY: y, button: 0, bubbles: true }));
  const click = (canvas: HTMLElement, x: number, y: number) => { pointer(canvas, 'pointerdown', x, y); pointer(canvas, 'pointerup', x, y); };

  it('selects by vertex, edge and triangle, drags a vertex, and ignores clicks while only shown', async () => {
    const hook = renderHook(() => useNavmeshEditor({
      cell: host, cellKey: '000900:Nav.esp', patchPlugin: 'Nav.esp', appendLog: () => {},
      ensurePatch: async () => 'Nav.esp', exclusive: async run => run(), mutate: async () => null,
    }));
    const c = () => (hook.result.current.panel as ReactElement<{ c: NavmeshController }> | null)?.props.c;
    const canvas = document.createElement('canvas');
    document.body.appendChild(canvas);
    canvas.getBoundingClientRect = () => ({ left: 0, top: 0, width: 200, height: 200, right: 200, bottom: 200, x: 0, y: 0, toJSON: () => ({}) });
    const camera = new THREE.OrthographicCamera(-100, 100, 100, -100, 0.1, 1000);
    camera.position.set(50, 50, 100);
    camera.updateMatrixWorld();
    const detach = hook.result.current.onSceneReady({ scene: new THREE.Scene(), camera, canvas, worldCenter: new THREE.Vector3() });

    act(() => hook.result.current.setShown(true));
    await waitFor(() => expect(hook.result.current.controller.model).not.toBeNull());
    act(() => click(canvas, 50, 150));
    expect(hook.result.current.controller.selection).toEqual(EMPTY_SELECTION);

    act(() => { window.dispatchEvent(new KeyboardEvent('keydown', { key: 'e', ctrlKey: true })); });
    await waitFor(() => expect(c()?.model).not.toBeNull());
    act(() => click(canvas, 50, 150));
    expect(c()!.selection.vertices).toEqual([0]);

    act(() => c()!.setTool('edge'));
    act(() => click(canvas, 100, 150));
    expect(c()!.selection.edge).toEqual([0, 1]);

    act(() => c()!.setTool('triangle'));
    act(() => click(canvas, 83, 117));
    expect(c()!.selection.triangles).toEqual([0]);

    act(() => c()!.setTool('vertex'));
    act(() => { pointer(canvas, 'pointerdown', 50, 150); pointer(canvas, 'pointermove', 70, 150); pointer(canvas, 'pointerup', 70, 150); });
    expect(c()!.model!.vertices[0][0]).toBeCloseTo(20, 3);
    expect(c()!.dirty).toBe(true);

    detach();
    canvas.remove();
    hook.unmount();
  });
});
