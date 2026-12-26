import type { NifHost } from '../../core/backend';
import type { NifGeo, NifShapeGeo } from './nifGeo';
import type { UvPoint, UvXform } from '../../util/uvMath';
import type { SelectMode } from '../../util/uvOps';
import type { UndoHistory } from '../../util/undoHistory';

export type UvShape = NifShapeGeo & { block: number };
export type UvMap = Record<number, number[]>;
export type Doc = { cur: UvMap; hist: UndoHistory<UvMap> };
export type Gesture = { kind: 'G' | 'S' | 'R'; start: number[]; sel: ReadonlySet<number>; pivot: UvPoint; origin: UvPoint; pointer: UvPoint; axis: 'x' | 'y' | null };
export type Press = { x: number; y: number; hits: number[]; shift: boolean; moved: boolean };
export type Xf = { du: number; dv: number; sx: number; sy: number; deg: number };

export const PICK_PX = 8;
export const FLIP_PIVOT: UvPoint = { u: 0.5, v: 0.5 };
export const DEFAULT_XF: Xf = { du: 0, dv: 0, sx: 1, sy: 1, deg: 0 };
export const MODES: readonly SelectMode[] = ['vertex', 'edge', 'face', 'island'];

export const EMPTY_UVS: number[] = [];
export const sameUvs = (a: readonly number[], b: readonly number[]) => a.length === b.length && a.every((x, i) => x === b[i]);
export const isUvShape = (s: NifShapeGeo): s is UvShape => (s.uvs.length > 0 || (s.uvs2?.length ?? 0) > 0) && typeof s.block === 'number';
export const initialUvs = (shapes: UvShape[], channel: number): UvMap =>
  Object.fromEntries(shapes.map((s): [number, number[]] => [s.block, channel === 1 ? (s.uvs2 ?? EMPTY_UVS) : s.uvs]));
export const nearestOf = (uvs: readonly number[], verts: ReadonlySet<number>, u: number, v: number, maxDist: number) => {
  let best = -1, bestD = maxDist * maxDist;
  for (const i of verts) {
    const d = (uvs[2 * i] - u) ** 2 + (uvs[2 * i + 1] - v) ** 2;
    if (d <= bestD) { best = i; bestD = d; }
  }
  return best;
};

export function gestureXf(g: Gesture, p: UvPoint): UvXform {
  const id: UvXform = { tx: 0, ty: 0, sx: 1, sy: 1, rotRad: 0, pivot: g.pivot };
  if (g.kind === 'G') return { ...id, tx: g.axis === 'y' ? 0 : p.u - g.origin.u, ty: g.axis === 'x' ? 0 : p.v - g.origin.v };
  if (g.kind === 'R') return { ...id, rotRad: Math.atan2(p.v - g.pivot.v, p.u - g.pivot.u) - Math.atan2(g.origin.v - g.pivot.v, g.origin.u - g.pivot.u) };
  const a = Math.hypot(g.origin.u - g.pivot.u, g.origin.v - g.pivot.v);
  const d = a < 1e-9 ? 1 : Math.hypot(p.u - g.pivot.u, p.v - g.pivot.v) / a;
  return { ...id, sx: g.axis === 'y' ? 1 : d, sy: g.axis === 'x' ? 1 : d };
}

export const modalLabel = (g: Gesture) =>
  `${g.kind === 'G' ? 'Move' : g.kind === 'S' ? 'Scale' : 'Rotate'}${g.axis ? ` (${g.axis.toUpperCase()} only)` : ''} -- Enter or click commits, Esc cancels`;
export interface UvEditorProps {
  geo: NifGeo;
  nif: NifHost;
  nifPath: string;
  texRoot: string;
  onSaved: (result: string) => void | Promise<void>;
  onDirtyChange: (dirty: boolean) => void;
  onSavingChange?: (saving: boolean) => void;
  appendLog: (line: string) => void;
  onSelectionChange?: (block: number | undefined, verts: readonly number[]) => void;
  onApi?: (api: { applyPick: (block: number, verts: readonly number[]) => boolean } | null) => void;
}

export const allOf = (u: readonly number[]): ReadonlySet<number> => new Set(Array.from({ length: u.length >> 1 }, (_, i) => i));
