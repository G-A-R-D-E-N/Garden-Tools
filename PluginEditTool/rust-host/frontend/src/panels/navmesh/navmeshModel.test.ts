import { describe, expect, it, vi } from 'vitest';
import {
  auditSummary, describeTriangle, doorTriangles, edgeSegments, findingLabel, findingTriangles, fitView,
  hasUnnamedFlags, loadAudit, loadGeometry, coverEdges, triangleFlagNames, loadPages, panView, project, zoomView,
  type AuditResult, type NavmeshGeometry, type NavmeshReader, type NavmeshTriangle, type Point3,
} from './navmeshModel';

function triangle(index: number, partial: Partial<NavmeshTriangle> = {}): NavmeshTriangle {
  return {
    index, vertices: [0, 1, 2], edges: [-1, -1, -1], extraEdge: [false, false, false],
    clearance: 0, traversal: 0, flags: 0, ...partial,
  };
}

const geometry: NavmeshGeometry = {
  navmesh: '000801:Base.esm',
  vertices: [[0, 0, 0], [100, 0, 0], [0, 200, 0], [100, 200, 0]],
  triangles: [
    triangle(0, { edges: [1, -1, 0], extraEdge: [false, false, true], flags: 0x4 }),
    triangle(1, { vertices: [1, 3, 2], flags: 0x24 }),
  ],
  edgeLinks: [{ index: 0, type: 0, navmesh: '000802:Base.esm', triangle: 5, edge: 1 }],
  doors: [{ triangle: 1, crc: 7, door: '000811:Base.esm' }],
};

describe('loadPages', () => {
  // Detects: a navmesh with more rows than one page must be read to the end, or the viewer silently draws a partial mesh.
  it('keeps requesting from the number of rows already read until the total is reached', async () => {
    const offsets: number[] = [];
    const rows = [1, 2, 3, 4, 5];
    const items = await loadPages<number>(async offset => {
      offsets.push(offset);
      const page = rows.slice(offset, offset + 2);
      return JSON.stringify({ total: rows.length, returned: page.length, items: page });
    });
    expect(items).toEqual(rows);
    expect(offsets).toEqual([0, 2, 4]);
  });

  // Detects: a backend that returns an empty page before the reported total must end the loop instead of hanging the panel.
  it('stops on an empty page even when the total says more rows exist', async () => {
    const fetchPage = vi.fn(async () => JSON.stringify({ total: 10, returned: 0, items: [] }));
    expect(await loadPages<number>(fetchPage)).toEqual([]);
    expect(fetchPage).toHaveBeenCalledTimes(1);
  });

  // Detects: an error reply must surface its message instead of being read as an empty navmesh.
  it('throws the backend error text', async () => {
    await expect(loadPages<number>(async () => JSON.stringify({ error: 'Navmesh not found: 000899:Base.esm' })))
      .rejects.toThrow('Navmesh not found: 000899:Base.esm');
  });
});

describe('loadGeometry', () => {
  // Detects: vertices, triangles, links and doors must all be gathered, with vertices as x, y, z tuples in index order.
  it('combines the three navmesh sections into one geometry', async () => {
    const reader = {
      GetNavmeshVertices: vi.fn(async () => JSON.stringify({
        total: 2, returned: 2, items: [{ index: 0, x: 1, y: 2, z: 3 }, { index: 1, x: 4, y: 5, z: 6 }],
      })),
      GetNavmeshTriangles: vi.fn(async () => JSON.stringify({ total: 1, returned: 1, items: [triangle(0)] })),
      GetNavmeshLinks: vi.fn(async () => JSON.stringify({ edgeLinks: geometry.edgeLinks, doors: geometry.doors })),
    } as unknown as NavmeshReader;
    const loaded = await loadGeometry(reader, '000801:Base.esm');
    expect(loaded.vertices).toEqual([[1, 2, 3], [4, 5, 6]]);
    expect(loaded.triangles).toHaveLength(1);
    expect(loaded.doors[0].door).toBe('000811:Base.esm');
    expect(reader.GetNavmeshVertices).toHaveBeenCalledWith('000801:Base.esm', 0, 2000);
  });
});

describe('view maths', () => {
  // Detects: navmesh Y points north but SVG Y points down, so the view must be built on flipped Y or the mesh draws mirrored.
  it('flips Y when projecting and fits every vertex inside the view', () => {
    expect(project([10, 20, 5])).toEqual([10, -20]);
    const view = fitView(geometry.vertices, 1.6);
    expect(view.w / view.h).toBeCloseTo(1.6);
    for (const vertex of geometry.vertices) {
      const [x, y] = project(vertex);
      expect(x).toBeGreaterThanOrEqual(view.x);
      expect(x).toBeLessThanOrEqual(view.x + view.w);
      expect(y).toBeGreaterThanOrEqual(view.y);
      expect(y).toBeLessThanOrEqual(view.y + view.h);
    }
  });

  // Detects: a single point or an empty mesh must still give a finite view, or the SVG gets NaN attributes.
  it('gives a finite view for empty and single-point meshes', () => {
    for (const vertices of [[] as Point3[], [[5, 5, 0]] as Point3[]]) {
      const view = fitView(vertices, 1.6);
      expect([view.x, view.y, view.w, view.h].every(Number.isFinite)).toBe(true);
      expect(view.w).toBeGreaterThan(0);
    }
  });

  // Detects: wheel zoom must keep the point under the cursor fixed, or the mesh slides away while zooming.
  it('zooms about a point without moving that point', () => {
    const view = { x: 0, y: 0, w: 160, h: 100 };
    const zoomed = zoomView(view, 2, 40, 25);
    expect(zoomed.w).toBe(80);
    expect(zoomed.h).toBe(50);
    expect(40 - zoomed.x).toBeCloseTo((40 - view.x) / 2);
    expect(25 - zoomed.y).toBeCloseTo((25 - view.y) / 2);
  });

  // Detects: dragging right must move the content right, which means the view box moves left.
  it('pans opposite to the drag', () => {
    expect(panView({ x: 10, y: 10, w: 100, h: 50 }, 5, -3)).toEqual({ x: 5, y: 13, w: 100, h: 50 });
  });
});

describe('triangle data', () => {
  // Detects: free edges and cross-navmesh links are the two things the viewer draws on top of the fill; neighbour edges must not be drawn.
  it('draws only free and linked edges', () => {
    const segments = edgeSegments(geometry);
    expect(segments.map(s => `${s.triangle}:${s.edge}:${s.kind}`)).toEqual([
      '0:1:open', '0:2:link', '1:0:open', '1:1:open', '1:2:open',
    ]);
    expect(segments[0]).toMatchObject({ x1: 100, y1: -0, x2: 0, y2: -200 });
  });

  // Detects: a triangle whose vertex index is outside the table must be skipped, not throw while building edge segments.
  it('ignores triangles that point at missing vertices', () => {
    const broken: NavmeshGeometry = { ...geometry, triangles: [triangle(0, { vertices: [0, 1, 9] })] };
    expect(edgeSegments(broken).map(s => s.edge)).toEqual([0]);
  });

  // Detects: edge-link bits and named flags must not count as flags to highlight, only unnamed triangle bits.
  it('treats only unnamed triangle bits as flags to highlight', () => {
    expect(hasUnnamedFlags(triangle(0, { flags: 0x7 }))).toBe(false);
    expect(hasUnnamedFlags(triangle(0, { flags: 0x24 }))).toBe(false);
    expect(hasUnnamedFlags(triangle(0, { flags: 0x4000_0000 }))).toBe(false);
    expect(hasUnnamedFlags(triangle(0, { flags: 0x80 }))).toBe(true);
    expect(doorTriangles(geometry)).toEqual(new Set([1]));
  });

  // Detects: the detail view must tell a neighbour index from an edge-link index, and show the link target, flags in hex and the door.
  it('describes neighbours, links, free edges, flags and doors', () => {
    const first = describeTriangle(geometry, 0);
    expect(first?.edges.map(e => e.text)).toEqual([
      'neighbour triangle 1',
      'free (no neighbour)',
      'link to 000802:Base.esm triangle 5 edge 1',
    ]);
    expect(first?.flagsHex).toBe('0x4');
    const second = describeTriangle(geometry, 1);
    expect(second?.doors).toEqual(['000811:Base.esm']);
    expect(second?.flagsHex).toBe('0x24');
    expect(describeTriangle(geometry, 9)).toBeNull();
  });

  // Detects: the flag word must split into named triangle flags (low half) and per-edge cover (high half).
  it('names triangle flags and decodes cover per edge', () => {
    expect(triangleFlagNames(0x0E24)).toEqual(['Overlapping', 'Water', 'Door', 'Found']);
    expect(triangleFlagNames(0x0180)).toEqual(['other 0x180']);
    expect(coverEdges(0x24)).toEqual([]);
    const cover = (0x4000 | (0x1 << 6) | 0x20 | 0x10 | 0x8) << 16;
    expect(coverEdges(cover)).toEqual([
      'edge 0-1: cover 128, left and right',
      'edge 1-2: wall, no cover',
      'autogen cover',
    ]);
    expect(coverEdges((0xF | 0x8000) << 16 >>> 0)).toEqual(['edge 0-1: max cover', 'other cover bits 0x8000']);
  });

  // Detects: a link slot that has no row must be reported as missing, not shown as a neighbour.
  it('marks a link slot with no row as missing', () => {
    const lonely: NavmeshGeometry = { ...geometry, edgeLinks: [] };
    expect(describeTriangle(lonely, 0)?.edges[2].text).toBe('link 0 (missing)');
  });
});

describe('audit helpers', () => {
  const result: AuditResult = {
    scope: 'worldspace', target: '000800:Base.esm', navmeshes: 2, triangles: 9, skippedTriangles: 1, components: 2,
    outerEdges: 4, brokenLinks: 0, openBorderEdges: 1, islands: 1, unreadable: ['000803:Base.esm'], total: 2,
    truncated: false,
    items: [
      { kind: 'openBorderEdge', navmesh: '000801:Base.esm', triangle: 3, edge: 1, target: '', size: 0 },
      { kind: 'island', navmesh: '000801:Base.esm', triangle: 3, edge: 0, target: '', size: 1 },
    ],
  };

  // Detects: an island on a triangle that also has a seam must still show as an island, and findings of other navmeshes must not tint this one.
  it('maps findings to triangles of one navmesh with islands winning', () => {
    expect(findingTriangles(result.items, '000801:Base.esm').get(3)).toBe('island');
    expect(findingTriangles(result.items, '000802:Base.esm').size).toBe(0);
  });

  // Detects: the summary must carry the totals and every caveat count, so a partial audit never reads as a clean one.
  it('summarises totals and caveats', () => {
    const text = auditSummary(result);
    expect(text).toContain('2 navmeshes, 9 triangles');
    expect(text).toContain('1 open seam edges');
    expect(text).toContain('4 boundary edges toward cells with no navmesh');
    expect(text).toContain('1 invalid triangles skipped');
    expect(text).toContain('1 navmeshes unreadable');
  });

  // Detects: finding rows must say what is wrong in words for each kind.
  it('labels each finding kind', () => {
    expect(findingLabel(result.items[1])).toBe('island of 1 triangle');
    expect(findingLabel(result.items[0])).toBe('open seam, edge 1');
    expect(findingLabel({ ...result.items[0], kind: 'brokenLink', target: '000802:Base.esm' }))
      .toBe('broken link, edge 1 to 000802:Base.esm');
  });
});

describe('loadAudit', () => {
  it('says plainly that a host without the audit method cannot run it', async () => {
    await expect(loadAudit({} as NavmeshReader, 'Commonwealth')).rejects.toThrow('not available in this host yet');
  });
});
