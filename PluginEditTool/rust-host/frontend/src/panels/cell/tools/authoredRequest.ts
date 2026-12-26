import type { AuthoredRequest, CellFieldSub, PlacementTransform } from '../../../core/backend';

export interface TransformForm { x: string; y: string; z: string; rx: string; ry: string; rz: string; }

export const emptyTransform = (): TransformForm => ({ x: '0', y: '0', z: '0', rx: '0', ry: '0', rz: '0' });

export const transformAt = (p: { x: number; y: number; z: number } | null | undefined): TransformForm => ({
  ...emptyTransform(), ...(p ? { x: String(p.x), y: String(p.y), z: String(p.z) } : {}),
});

type Built<T> = { value: T } | { error: string };

const num = (text: string): number | null => (text.trim() !== '' && Number.isFinite(Number(text)) ? Number(text) : null);

export function parseTransform(form: TransformForm): Built<AuthoredRequest['transform']> {
  const v = { x: num(form.x), y: num(form.y), z: num(form.z), rx: num(form.rx), ry: num(form.ry), rz: num(form.rz) };
  if (Object.values(v).some(n => n === null)) return { error: 'Position and rotation must be numbers.' };
  const rad = (d: number) => (d * Math.PI) / 180;
  return { value: { x: v.x!, y: v.y!, z: v.z!, rx: rad(v.rx!), ry: rad(v.ry!), rz: rad(v.rz!) } };
}

export function parseSize(parts: [string, string, string], allowZero: boolean): Built<{ x: number; y: number; z: number }> {
  const [x, y, z] = parts.map(num);
  if (x === null || y === null || z === null || [x, y, z].some(n => n < 0 || (!allowZero && n === 0))) {
    return { error: allowZero ? 'Sizes must be numbers that are not negative.' : 'Sizes must be positive numbers.' };
  }
  return { value: { x, y, z } };
}

export const parsePositive = (text: string, what: string): Built<number> => {
  const n = num(text);
  return n !== null && n > 0 ? { value: n } : { error: `${what} must be a positive number.` };
};

export const PRIMITIVE_TYPES = [
  { id: 1, label: 'Box (trigger or collision)' },
  { id: 2, label: 'Sphere' },
  { id: 3, label: 'Plane' },
] as const;

export function hexToColor(hex: string): [number, number, number, number] {
  const n = /^#?([0-9a-f]{6})$/i.exec(hex)?.[1] ?? 'ffffff';
  const part = (i: number) => Math.round((parseInt(n.slice(i, i + 2), 16) / 255) * 1000) / 1000;
  return [part(0), part(2), part(4), 1];
}

export type SplinePoint = { x: number; y: number; z: number };

export interface SplineForm { slack: string; thickness: string; wind: boolean }

export const emptySplineForm = (): SplineForm => ({ slack: '0.1', thickness: '4', wind: false });

export interface SplineRequest { transform: PlacementTransform; fields: Record<string, CellFieldSub[]> }

export function buildSpline(
  start: SplinePoint | null, end: SplinePoint | null, base: string, form: SplineForm,
): { value: SplineRequest } | { error: string } {
  if (!base) return { error: 'Choose a Bendable Spline base first.' };
  if (!start || !end) return { error: 'Pick both ends of the spline.' };
  const half = { x: (end.x - start.x) / 2, y: (end.y - start.y) / 2, z: (end.z - start.z) / 2 };
  if (half.x === 0 && half.y === 0 && half.z === 0) return { error: 'The two ends are at the same point.' };
  const slack = num(form.slack);
  if (slack === null || slack < 0) return { error: 'Slack must be a number that is not negative.' };
  const thickness = num(form.thickness);
  if (thickness === null || thickness <= 0) return { error: 'Thickness must be a positive number.' };
  const transform = { x: start.x + half.x, y: start.y + half.y, z: start.z + half.z, rx: 0, ry: 0, rz: 0 };
  const xbsd: CellFieldSub = ['XBSD', slack, thickness, half.x, half.y, half.z, form.wind ? 1 : 0];
  return { value: { transform, fields: { spline: [xbsd] } } };
}
