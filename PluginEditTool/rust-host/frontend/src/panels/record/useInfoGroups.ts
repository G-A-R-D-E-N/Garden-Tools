import type { RefByEntry, UseKind } from '../../core/backend';

export const USE_KIND_ORDER: readonly UseKind[] = ['Cell', 'Quest', 'LeveledList', 'Script', 'Other'];

const LABELS: Record<UseKind, string> = {
  Cell: 'Cells',
  Quest: 'Quests',
  LeveledList: 'Leveled lists',
  Script: 'Scripts',
  Other: 'Other records',
};

export interface UseGroup { kind: UseKind; label: string; entries: RefByEntry[]; total: number }

export const refCount = (entry: RefByEntry): number => entry.Refs ?? 1;

export function groupUseInfo(entries: RefByEntry[]): UseGroup[] {
  const buckets = new Map<UseKind, RefByEntry[]>();
  for (const entry of entries) {
    const kind = entry.Kind ?? 'Other';
    const list = buckets.get(kind);
    if (list) list.push(entry); else buckets.set(kind, [entry]);
  }
  return USE_KIND_ORDER.flatMap(kind => {
    const list = buckets.get(kind);
    if (!list) return [];
    return [{ kind, label: LABELS[kind], entries: list, total: list.reduce((sum, e) => sum + refCount(e), 0) }];
  });
}
