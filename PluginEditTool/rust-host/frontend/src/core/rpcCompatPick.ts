export type Row = Record<string, unknown>;

export const str = (row: Row, ...keys: string[]): string | undefined =>
  keys.map(k => row[k]).find((v): v is string => typeof v === 'string');
export const num = (row: Row, ...keys: string[]): number | undefined =>
  keys.map(k => row[k]).find((v): v is number => typeof v === 'number');
export const list = (value: unknown): unknown[] => (Array.isArray(value) ? value : []);
export const text = (value: unknown, fallback = ''): string => (typeof value === 'string' ? value : fallback);

export const parseJsonLoose = (value: unknown): unknown => {
  let current = value;
  for (let i = 0; i < 3 && typeof current === 'string'; i++) {
    const trimmed = current.trim();
    if (!trimmed || (trimmed[0] !== '{' && trimmed[0] !== '[' && trimmed[0] !== '"')) break;
    try { current = JSON.parse(trimmed); } catch { break; }
  }
  return current;
};
