import type { BatchRow, EslVerdict, LoadOrderHealthRow, getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';

export type SortKey = 'order' | 'name' | 'kind' | 'esl' | 'itm' | 'udr' | 'writable';

export const VERDICT_LABEL: Record<EslVerdict, string> = {
  already_light: 'Already light',
  eligible: 'Can be flagged',
  needs_compaction: 'Needs compaction',
  cannot: 'Cannot',
};

const VERDICT_RANK: Record<EslVerdict, number> = { eligible: 0, needs_compaction: 1, cannot: 2, already_light: 3 };

const count = (value: number | null) => value ?? -1;

export function compareRows(a: LoadOrderHealthRow, b: LoadOrderHealthRow, key: SortKey): number {
  switch (key) {
    case 'name': return a.Name.localeCompare(b.Name);
    case 'kind': return a.Kind.localeCompare(b.Kind);
    case 'esl': return VERDICT_RANK[a.EslVerdict] - VERDICT_RANK[b.EslVerdict];
    case 'itm': return count(a.Itm) - count(b.Itm);
    case 'udr': return count(a.Udr) - count(b.Udr);
    case 'writable': return Number(b.Writable) - Number(a.Writable);
    default: return a.LoadOrder - b.LoadOrder;
  }
}

export const parse = <T,>(raw: string | object): T => (typeof raw === 'string' ? JSON.parse(raw) : raw) as T;

export const previewKey = (names: string[], itm: boolean, udr: boolean) =>
  [...names].sort().join('|') + `#${itm}${udr}`;

export function stagedAfter(current: string[], batch: BatchRow[]): string[] {
  return [...new Set([
    ...current,
    ...batch.filter(row => row.Status === 'flagged' || row.Pending).map(row => row.Plugin),
  ])];
}

export async function saveStaged(backend: NonNullable<ReturnType<typeof getBackend>>, staged: string[]) {
  const failed: string[] = [];
  const saved: string[] = [];
  for (const name of staged) {
    try {
      const raw = await backend.SavePlugin(name, '');
      if (/"ok"\s*:\s*true/.test(typeof raw === 'string' ? raw : JSON.stringify(raw))) saved.push(name);
      else failed.push(`${name}: ${String(raw)}`);
    } catch (e) {
      failed.push(`${name}: ${errorText(e)}`);
    }
  }
  return { saved, failed };
}
