import type { SegmentTable } from '../../../nifmodes/segmentsModel';
import type { NifShapeGeo } from '../nifGeo';

export type PaintPoint = [number, number, number];
export type PaintTool = 'add' | 'subtract' | 'replace' | 'smooth' | 'blur' | 'gradient' | 'flood' | 'segment' | 'mask' | 'unmask';
export type PaintDisplay = 'weights' | 'segments' | 'plain';
export type PaintFalloff = 'smoothstep' | 'linear' | 'constant';

export const PAINT_TOOLS: { id: PaintTool; label: string; hint: string }[] = [
  { id: 'add', label: 'Add', hint: 'Drag to add weight to the bone. Shift smooths.' },
  { id: 'subtract', label: 'Remove', hint: 'Drag to take weight from the bone. Shift smooths.' },
  { id: 'replace', label: 'Replace', hint: 'Drag to move the bone toward the target weight. Shift smooths.' },
  { id: 'smooth', label: 'Smooth', hint: 'Drag to average each vertex with its direct neighbours.' },
  { id: 'blur', label: 'Blur', hint: 'Drag to average over two edges, across seams.' },
  { id: 'gradient', label: 'Gradient', hint: 'Click a start point, then an end point.' },
  { id: 'flood', label: 'Flood', hint: 'Click to fill the connected piece, stopping at masked vertices.' },
  { id: 'segment', label: 'Segment', hint: 'Drag to move triangles into the chosen segment.' },
  { id: 'mask', label: 'Mask', hint: 'Drag to protect vertices from weight painting.' },
  { id: 'unmask', label: 'Unmask', hint: 'Drag to release protected vertices.' },
];

export interface PaintSettings {
  tool: PaintTool;
  falloff: PaintFalloff;
  radius: number;
  strength: number;
  bone: number;
  target: number;
  start: number;
  segment: number;
  subSegment: number | null;
  locked: number[];
}

export const DEFAULT_SETTINGS: PaintSettings = {
  tool: 'add', falloff: 'smoothstep', radius: 1, strength: 0.25, bone: 0, target: 1, start: 0,
  segment: 0, subSegment: null, locked: [],
};

export const MAX_STROKE_POINTS = 1024;
const STROKE_SPACING = 0.25;

export const isMaskTool = (tool: PaintTool) => tool === 'mask' || tool === 'unmask';

export const shiftTool = (tool: PaintTool, shift: boolean): PaintTool =>
  shift && (tool === 'add' || tool === 'subtract' || tool === 'replace' || tool === 'blur') ? 'smooth' : tool;

const distance = (a: PaintPoint, b: PaintPoint) => Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);

export function extendStroke(points: PaintPoint[], next: PaintPoint, radius: number): boolean {
  if (points.length >= MAX_STROKE_POINTS) return false;
  if (points.length > 0 && distance(points[points.length - 1], next) < radius * STROKE_SPACING) return false;
  points.push(next);
  return true;
}

export function strokeRequest(
  settings: PaintSettings, tool: PaintTool, block: number, centers: PaintPoint[], end: PaintPoint | null, masked: number[],
): { op: 'skin_paint' | 'segment_paint'; args: Record<string, unknown> } {
  if (isMaskTool(tool)) throw new Error('masking does not write the file');
  if (!centers.length) throw new Error('the stroke has no points');
  if (!Number.isFinite(settings.radius) || settings.radius <= 0) throw new Error('the brush radius must be above 0');
  if (tool === 'segment') {
    const args: Record<string, unknown> = { block, radius: settings.radius, segment: settings.segment, centers };
    if (settings.subSegment !== null) args.sub_segment = settings.subSegment;
    return { op: 'segment_paint', args };
  }
  if (!Number.isFinite(settings.strength) || settings.strength < 0) throw new Error('the brush strength must not be negative');
  const args: Record<string, unknown> = {
    block, mode: tool, falloff: settings.falloff, radius: settings.radius, strength: settings.strength,
    locked: settings.locked, masked, centers,
  };
  if (tool !== 'smooth' && tool !== 'blur') args.bone = settings.bone;
  if (tool === 'replace' || tool === 'gradient' || tool === 'flood') args.target = settings.target;
  if (tool === 'gradient') {
    if (!end || distance(end, centers[0]) === 0) throw new Error('the gradient needs two different points');
    args.end = end;
    args.start = settings.start;
  }
  return { op: 'skin_paint', args };
}

export function vertexWeight(shape: NifShapeGeo, vertex: number, bone: number): number {
  const skin = shape.skin;
  if (!skin) return 0;
  let total = 0;
  for (let slot = vertex * 4; slot < vertex * 4 + 4; slot++) {
    if (skin.boneIndices[slot] === bone) total += skin.weights[slot] ?? 0;
  }
  return total;
}

export function heatColour(weight: number): PaintPoint {
  const w = Math.min(Math.max(weight, 0), 1);
  return w < 0.5 ? [0, w * 2, 1 - w * 2] : [(w - 0.5) * 2, 1 - (w - 0.5) * 2, 0];
}

export function triangleSegments(table: SegmentTable, triangles: number): { segment: number; sub: number }[] {
  const owners = Array.from({ length: triangles }, () => ({ segment: -1, sub: -1 }));
  table.segments.forEach((segment, index) => {
    const first = Math.floor(segment.startIndex / 3);
    for (let t = first; t < first + segment.primitives && t < triangles; t++) owners[t].segment = index;
    segment.subSegments.forEach((sub, subIndex) => {
      const from = Math.floor(sub.startIndex / 3);
      for (let t = from; t < from + sub.primitives && t < triangles; t++) owners[t].sub = subIndex;
    });
  });
  return owners;
}

export function segmentColour(segment: number, sub: number): PaintPoint {
  if (segment < 0) return [0.25, 0.25, 0.25];
  const hue = ((segment * 137.508) % 360) / 60;
  const value = sub < 0 ? 0.9 : 0.9 - (sub % 4) * 0.15;
  const channel = (offset: number) => {
    const k = (offset + hue) % 6;
    return value - value * 0.7 * Math.max(0, Math.min(k, 4 - k, 1));
  };
  return [channel(5), channel(3), channel(1)];
}

export function verticesWithin(verts: number[], center: PaintPoint, radius: number): number[] {
  const hit: number[] = [];
  for (let v = 0; v * 3 + 2 < verts.length; v++) {
    if (Math.hypot(verts[v * 3] - center[0], verts[v * 3 + 1] - center[1], verts[v * 3 + 2] - center[2]) < radius) hit.push(v);
  }
  return hit;
}

const PLAIN: PaintPoint = [0.6, 0.62, 0.66];
const MASKED: PaintPoint = [0.75, 0.1, 0.75];

export function cornerColours(shape: NifShapeGeo, view: {
  display: PaintDisplay; bone: number; table: SegmentTable | null; masked: ReadonlySet<number>;
}): Float32Array {
  const colours = new Float32Array(shape.tris.length * 3);
  const owners = view.display === 'segments' && view.table ? triangleSegments(view.table, shape.tris.length / 3) : null;
  shape.tris.forEach((vertex, corner) => {
    let colour = PLAIN;
    if (view.masked.has(vertex)) colour = MASKED;
    else if (owners) colour = segmentColour(owners[Math.floor(corner / 3)].segment, owners[Math.floor(corner / 3)].sub);
    else if (view.display === 'weights' && shape.skin) colour = heatColour(vertexWeight(shape, vertex, view.bone));
    colours.set(colour, corner * 3);
  });
  return colours;
}

export function extent(shapes: NifShapeGeo[]): number {
  const low = [Infinity, Infinity, Infinity];
  const high = [-Infinity, -Infinity, -Infinity];
  for (const shape of shapes) {
    shape.verts.forEach((value, i) => {
      low[i % 3] = Math.min(low[i % 3], value);
      high[i % 3] = Math.max(high[i % 3], value);
    });
  }
  const size = Math.max(high[0] - low[0], high[1] - low[1], high[2] - low[2]);
  return Number.isFinite(size) && size > 0 ? size : 1;
}
