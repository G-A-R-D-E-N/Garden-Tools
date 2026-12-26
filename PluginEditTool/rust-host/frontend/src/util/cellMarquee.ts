export interface ScreenRect { x0: number; y0: number; x1: number; y1: number }
export interface ScreenPoint { key: string; x: number; y: number }
export type SelectMode = 'replace' | 'add';

export const MARQUEE_MIN_PX = 6;

export function marqueeRect(ax: number, ay: number, bx: number, by: number): ScreenRect {
  return { x0: Math.min(ax, bx), y0: Math.min(ay, by), x1: Math.max(ax, bx), y1: Math.max(ay, by) };
}

export function isMarqueeDrag(ax: number, ay: number, bx: number, by: number): boolean {
  return Math.hypot(bx - ax, by - ay) >= MARQUEE_MIN_PX;
}

export function pointsInRect(points: readonly ScreenPoint[], rect: ScreenRect): string[] {
  const keys: string[] = [];
  for (const p of points) {
    if (p.x >= rect.x0 && p.x <= rect.x1 && p.y >= rect.y0 && p.y <= rect.y1) keys.push(p.key);
  }
  return keys;
}

export function mergeSelection(current: readonly string[], hits: readonly string[], mode: SelectMode): string[] {
  if (mode === 'replace') return [...new Set(hits)];
  return [...new Set([...current, ...hits])];
}

export function toggleSelection(current: readonly string[], key: string): string[] {
  return current.includes(key) ? current.filter(k => k !== key) : [...current, key];
}

export function primaryOf(keys: readonly string[], preferred: string | null): string | null {
  if (preferred && keys.includes(preferred)) return preferred;
  return keys.length > 0 ? keys[keys.length - 1] : null;
}
