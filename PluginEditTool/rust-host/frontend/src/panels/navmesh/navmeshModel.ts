export type Point3 = [number, number, number];

export interface NavmeshInfoEntry {
  formKey: string;
  persistent: boolean;
  triangleCount?: number;
  vertexCount?: number;
  edgeLinkCount?: number;
  doorCount?: number;
  error?: string;
}

export interface NavmeshInfo {
  cellFormKey: string;
  cellEditorId?: string;
  navmeshes: NavmeshInfoEntry[];
  error?: string;
}

export interface NavmeshTriangle {
  index: number;
  vertices: [number, number, number];
  edges: [number, number, number];
  extraEdge: [boolean, boolean, boolean];
  clearance: number;
  traversal: number;
  flags: number;
}

export interface NavmeshEdgeLink {
  index: number;
  type: number;
  navmesh: string;
  triangle: number;
  edge: number;
}

export interface NavmeshDoor {
  triangle: number;
  crc: number;
  door: string;
}

export interface NavmeshGeometry {
  navmesh: string;
  vertices: Point3[];
  triangles: NavmeshTriangle[];
  edgeLinks: NavmeshEdgeLink[];
  doors: NavmeshDoor[];
}

export type AuditKind = 'brokenLink' | 'openBorderEdge' | 'island';

export interface AuditFinding {
  kind: AuditKind;
  navmesh: string;
  triangle: number;
  edge: number;
  target: string;
  size: number;
}

export interface AuditResult {
  scope: string;
  target: string;
  navmeshes: number;
  triangles: number;
  skippedTriangles: number;
  components: number;
  outerEdges: number;
  brokenLinks: number;
  openBorderEdges: number;
  islands: number;
  unreadable: string[];
  total: number;
  truncated: boolean;
  items: AuditFinding[];
  error?: string;
}

export interface NavmeshReader {
  GetNavmeshInfo(cellId: string): Promise<string>;
  GetNavmeshVertices(navmesh: string, offset: number, limit: number): Promise<string>;
  GetNavmeshTriangles(navmesh: string, offset: number, limit: number): Promise<string>;
  GetNavmeshLinks(navmesh: string): Promise<string>;
  GetNavmeshAudit(worldOrCell: string, offset: number, limit: number): Promise<string>;
}

export const PAGE_LIMIT = 2000;
export const AUDIT_LIMIT = 2000;
export const EXTRA_EDGE_BITS = 0x7;

interface Page<T> {
  total: number;
  returned: number;
  items: T[];
  error?: string;
}

function parseReply<T extends object>(text: string): T {
  const value = JSON.parse(text) as T & { error?: string };
  if (value.error) throw new Error(value.error);
  return value;
}

export async function loadPages<T>(fetchPage: (offset: number) => Promise<string>): Promise<T[]> {
  const out: T[] = [];
  for (;;) {
    const page = parseReply<Page<T>>(await fetchPage(out.length));
    out.push(...page.items);
    if (page.returned === 0 || out.length >= page.total) return out;
  }
}

export async function loadNavmeshInfo(reader: NavmeshReader, cellId: string): Promise<NavmeshInfo> {
  return parseReply<NavmeshInfo>(await reader.GetNavmeshInfo(cellId));
}

export async function loadGeometry(reader: NavmeshReader, navmesh: string): Promise<NavmeshGeometry> {
  const [vertices, triangles, links] = await Promise.all([
    loadPages<{ x: number; y: number; z: number }>(offset => reader.GetNavmeshVertices(navmesh, offset, PAGE_LIMIT)),
    loadPages<NavmeshTriangle>(offset => reader.GetNavmeshTriangles(navmesh, offset, PAGE_LIMIT)),
    reader.GetNavmeshLinks(navmesh).then(text => parseReply<{ edgeLinks: NavmeshEdgeLink[]; doors: NavmeshDoor[] }>(text)),
  ]);
  return {
    navmesh,
    vertices: vertices.map(v => [v.x, v.y, v.z] as Point3),
    triangles,
    edgeLinks: links.edgeLinks,
    doors: links.doors,
  };
}

export async function loadAudit(reader: NavmeshReader, worldOrCell: string): Promise<AuditResult> {
  if (typeof reader.GetNavmeshAudit !== 'function') throw new Error('Navmesh audit is not available in this host yet.');
  return parseReply<AuditResult>(await reader.GetNavmeshAudit(worldOrCell, 0, AUDIT_LIMIT));
}

export interface View {
  x: number;
  y: number;
  w: number;
  h: number;
}

export function project(point: Point3): [number, number] {
  return [point[0], -point[1]];
}

export function fitView(vertices: Point3[], aspect: number): View {
  if (vertices.length === 0) return { x: 0, y: 0, w: 100 * aspect, h: 100 };
  let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
  for (const vertex of vertices) {
    const [x, y] = project(vertex);
    minX = Math.min(minX, x); maxX = Math.max(maxX, x);
    minY = Math.min(minY, y); maxY = Math.max(maxY, y);
  }
  const width = Math.max(maxX - minX, 1);
  const height = Math.max(maxY - minY, 1);
  const pad = Math.max(width, height) * 0.05;
  let w = width + pad * 2;
  let h = height + pad * 2;
  if (w / h < aspect) w = h * aspect; else h = w / aspect;
  return { x: (minX + maxX) / 2 - w / 2, y: (minY + maxY) / 2 - h / 2, w, h };
}

export function zoomView(view: View, factor: number, cx: number, cy: number): View {
  const w = view.w / factor;
  const h = view.h / factor;
  return { x: cx - (cx - view.x) * (w / view.w), y: cy - (cy - view.y) * (h / view.h), w, h };
}

export function panView(view: View, dx: number, dy: number): View {
  return { ...view, x: view.x - dx, y: view.y - dy };
}

export function viewBoxText(view: View): string {
  return `${view.x} ${view.y} ${view.w} ${view.h}`;
}

export function trianglePoints(geometry: NavmeshGeometry, triangle: NavmeshTriangle): string | null {
  const points: string[] = [];
  for (const index of triangle.vertices) {
    const vertex = geometry.vertices[index];
    if (!vertex) return null;
    const [x, y] = project(vertex);
    points.push(`${x},${y}`);
  }
  return points.join(' ');
}

export type EdgeKind = 'open' | 'link';

export interface EdgeSegment {
  triangle: number;
  edge: number;
  kind: EdgeKind;
  x1: number;
  y1: number;
  x2: number;
  y2: number;
}

export function edgeSegments(geometry: NavmeshGeometry): EdgeSegment[] {
  const out: EdgeSegment[] = [];
  for (const triangle of geometry.triangles) {
    for (let edge = 0; edge < 3; edge += 1) {
      const slot = triangle.edges[edge];
      const kind: EdgeKind | null = slot < 0 ? 'open' : triangle.extraEdge[edge] ? 'link' : null;
      const a = geometry.vertices[triangle.vertices[edge]];
      const b = geometry.vertices[triangle.vertices[(edge + 1) % 3]];
      if (!kind || !a || !b) continue;
      const [x1, y1] = project(a);
      const [x2, y2] = project(b);
      out.push({ triangle: triangle.index, edge, kind, x1, y1, x2, y2 });
    }
  }
  return out;
}

export function hasUnnamedFlags(triangle: NavmeshTriangle): boolean {
  return (triangle.flags & 0xffff & ~NAMED_FLAG_BITS) !== 0;
}

const TRIANGLE_FLAGS: [number, string][] = [
  [3, 'Deleted'], [4, 'No Large Creatures'], [5, 'Overlapping'], [6, 'Preferred'], [9, 'Water'], [10, 'Door'], [11, 'Found'],
];
const NAMED_FLAG_BITS = TRIANGLE_FLAGS.reduce((mask, [bit]) => mask | (1 << bit), EXTRA_EDGE_BITS);

export function triangleFlagNames(flags: number): string[] {
  const names = TRIANGLE_FLAGS.filter(([bit]) => (flags >>> bit) & 1).map(([, name]) => name);
  const rest = flags & 0xffff & ~NAMED_FLAG_BITS;
  if (rest) names.push('other 0x' + rest.toString(16).toUpperCase());
  return names;
}

function coverLevel(value: number): string {
  if (value === 0) return 'open edge, no cover';
  if (value === 1) return 'wall, no cover';
  if (value === 2) return 'ledge cover';
  if (value === 3) return 'unused value 3';
  if (value === 15) return 'max cover';
  return `cover ${value * 16}`;
}

export function coverEdges(flags: number): string[] {
  const cover = (flags >>> 16) & 0xffff;
  if (!cover) return [];
  const out: string[] = [];
  for (const [edge, shift] of [['0-1', 0], ['1-2', 6]] as const) {
    const field = (cover >>> shift) & 0x3f;
    if (!field) continue;
    const sides = [field & 0x10 ? 'left' : '', field & 0x20 ? 'right' : ''].filter(Boolean).join(' and ');
    out.push(`edge ${edge}: ${coverLevel(field & 0xf)}${sides ? ', ' + sides : ''}`);
  }
  if (cover & 0x4000) out.push('autogen cover');
  const rest = cover & ~0x4fff;
  if (rest) out.push('other cover bits 0x' + rest.toString(16).toUpperCase());
  return out;
}

export function doorTriangles(geometry: NavmeshGeometry): Set<number> {
  return new Set(geometry.doors.map(door => door.triangle));
}

export function findingTriangles(findings: AuditFinding[], navmesh: string): Map<number, AuditKind> {
  const out = new Map<number, AuditKind>();
  for (const finding of findings) {
    if (finding.navmesh !== navmesh) continue;
    if (finding.kind === 'island' || !out.has(finding.triangle)) out.set(finding.triangle, finding.kind);
  }
  return out;
}

export interface EdgeDescription {
  edge: number;
  from: number;
  to: number;
  text: string;
}

export interface TriangleDetails {
  index: number;
  edges: EdgeDescription[];
  flagsHex: string;
  flagNames: string[];
  cover: string[];
  traversalHex: string;
  clearance: number;
  doors: string[];
}

export function describeTriangle(geometry: NavmeshGeometry, index: number): TriangleDetails | null {
  const triangle = geometry.triangles.find(t => t.index === index);
  if (!triangle) return null;
  const edges = triangle.edges.map((slot, edge): EdgeDescription => {
    let text = 'free (no neighbour)';
    if (slot >= 0 && !triangle.extraEdge[edge]) {
      text = `neighbour triangle ${slot}`;
    } else if (slot >= 0) {
      const link = geometry.edgeLinks.find(l => l.index === slot);
      text = link ? `link to ${link.navmesh} triangle ${link.triangle} edge ${link.edge}` : `link ${slot} (missing)`;
    }
    return { edge, from: triangle.vertices[edge], to: triangle.vertices[(edge + 1) % 3], text };
  });
  return {
    index,
    edges,
    flagsHex: '0x' + (triangle.flags >>> 0).toString(16).toUpperCase(),
    flagNames: triangleFlagNames(triangle.flags),
    cover: coverEdges(triangle.flags),
    traversalHex: '0x' + triangle.traversal.toString(16).toUpperCase(),
    clearance: triangle.clearance,
    doors: geometry.doors.filter(d => d.triangle === index).map(d => d.door),
  };
}

export function findingLabel(finding: AuditFinding): string {
  if (finding.kind === 'island') return `island of ${finding.size} triangle${finding.size === 1 ? '' : 's'}`;
  if (finding.kind === 'openBorderEdge') return `open seam, edge ${finding.edge}`;
  return `broken link, edge ${finding.edge}${finding.target ? ' to ' + finding.target : ''}`;
}

export function auditSummary(result: AuditResult): string {
  const parts = [
    `${result.navmeshes} navmeshes, ${result.triangles} triangles`,
    `${result.openBorderEdges} open seam edges`,
    `${result.islands} islands`,
    `${result.brokenLinks} broken links`,
  ];
  if (result.outerEdges > 0) parts.push(`${result.outerEdges} boundary edges toward cells with no navmesh`);
  if (result.skippedTriangles > 0) parts.push(`${result.skippedTriangles} invalid triangles skipped`);
  if (result.unreadable.length > 0) parts.push(`${result.unreadable.length} navmeshes unreadable`);
  return parts.join(', ');
}
