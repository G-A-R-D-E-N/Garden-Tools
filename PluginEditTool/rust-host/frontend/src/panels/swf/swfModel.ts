import { getSwf, type SwfHost } from '../../core/backend';

export type CharacterRow = { id: number; kind: string; tagIndex: number; name: string; imported: string };
export type LabelRow = { name: string; labelIndex: number; frame: number };
export type SelectedLabel = LabelRow & { timeline: number };
export type InstanceRow = {
  depth: number; character: number; name: string; x: number; y: number;
  scaleX: number; scaleY: number; rotation: number; instanceId: number;
  boundsX: number; boundsY: number; boundsWidth: number; boundsHeight: number;
  hasBounds: boolean; clipDepth: number;
};
export type StateReply = { changed?: boolean; revision: number; undo: number; redo: number; dirty: boolean; archived?: boolean; error?: string };
export type ArchiveSwfRow = { path: string; archive: string; size: number };
export type PlacementRow = { tagIndex: number; depth: number; character: number | null; insideSprite: boolean };
export type ActionTagRow = { tagIndex: number; code: number; insideSprite: boolean };
export type Commit = (reply: StateReply) => Promise<boolean>;

type ErrorReply = { error?: string };

export function host(): SwfHost | null {
  return getSwf() ?? null;
}

export function parse<T>(reply: string): T & ErrorReply {
  return JSON.parse(reply) as T & ErrorReply;
}

export function errorText(caught: unknown): string {
  return caught instanceof Error ? caught.message : String(caught);
}

export const TWIPS = 20;
const FIXED = 65536;
export type MatrixKey = 'x' | 'y' | 'scaleX' | 'scaleY' | 'rotate0' | 'rotate1';
export type BoundsKey = 'x0' | 'x1' | 'y0' | 'y1';
export const MATRIX_UNITS: Record<MatrixKey, number> = { x: TWIPS, y: TWIPS, scaleX: FIXED, scaleY: FIXED, rotate0: FIXED, rotate1: FIXED };

function showUnits(raw: number, unit: number): string {
  return String(Math.round((raw / unit) * 10000) / 10000);
}

export function rawFromDraft(draft: string, raw: number, unit: number): number {
  return draft === showUnits(raw, unit) ? raw : Math.round(Number(draft) * unit);
}

export function drafts<K extends string>(raw: Record<K, number>, units: Record<K, number>): Record<K, string> {
  const out = {} as Record<K, string>;
  for (const key of Object.keys(units) as K[]) out[key] = showUnits(raw[key], units[key]);
  return out;
}

export function stageSize(svg: string): { width: number; height: number } | null {
  const box = /viewBox="\s*[-\d.]+[\s,]+[-\d.]+[\s,]+([\d.]+)[\s,]+([\d.]+)\s*"/.exec(svg);
  if (!box) return null;
  const width = Number(box[1]);
  const height = Number(box[2]);
  return width > 0 && height > 0 ? { width, height } : null;
}
