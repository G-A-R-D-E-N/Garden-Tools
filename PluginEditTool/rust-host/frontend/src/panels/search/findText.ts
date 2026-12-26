export interface FindRecordHit { FormKey: string; EditorID: string; Type: string; Plugin: string; Field: string; Excerpt: string }
export interface FindSourceHit { Path: string; Script: string; Line: number; Text: string }

export interface FindAnswer<T> { hits: T[]; truncated: boolean; cancelled: boolean; error?: string; skippedOversized?: number; skippedUnreadable?: number }

interface RawAnswer<T> { Hits?: T[]; Truncated?: boolean; Cancelled?: boolean; error?: string; skippedOversized?: number; skippedUnreadable?: number }

export function parseFindAnswer<T>(raw: string): FindAnswer<T> {
  const parsed = JSON.parse(raw) as RawAnswer<T>;
  if (parsed.error) return { hits: [], truncated: false, cancelled: false, error: parsed.error };
  return {
    hits: parsed.Hits ?? [], truncated: !!parsed.Truncated, cancelled: !!parsed.Cancelled,
    skippedOversized: parsed.skippedOversized || undefined, skippedUnreadable: parsed.skippedUnreadable || undefined,
  };
}

export const fieldLabel = (field: string): string => field.slice(field.lastIndexOf('\\') + 1);
