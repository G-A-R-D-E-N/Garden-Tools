import type { TranslationApplyRow, TranslationRowData } from '../../core/backend';

export type TranslationFilter = 'all' | 'untranslated' | 'changed';
export type Edits = Record<string, { source: string; target: string }>;

const blank = (text: string) => text.trim() === '';

export const effectiveTarget = (row: TranslationRowData, edits: Edits) =>
  Object.hasOwn(edits, row.key) ? edits[row.key].target : row.target;

export const isChanged = (row: TranslationRowData, edits: Edits) =>
  Object.hasOwn(edits, row.key) && edits[row.key].target !== row.target;

export function rowStatus(row: TranslationRowData, edits: Edits): 'changed' | 'translated' | 'untranslated' {
  if (isChanged(row, edits)) return 'changed';
  const target = effectiveTarget(row, edits);
  return !blank(target) && target !== row.source ? 'translated' : 'untranslated';
}

export function setEdit(edits: Edits, row: TranslationRowData, target: string): Edits {
  const next = { ...edits };
  if (target === row.target) delete next[row.key];
  else next[row.key] = { source: row.source, target };
  return next;
}

export function filterRows(rows: TranslationRowData[], edits: Edits, filter: TranslationFilter, search: string) {
  const needle = search.trim().toLowerCase();
  return rows.filter(row => {
    if (filter === 'changed' && !isChanged(row, edits)) return false;
    if (filter === 'untranslated' && rowStatus(row, edits) !== 'untranslated') return false;
    if (!needle) return true;
    return [row.source, effectiveTarget(row, edits), row.editorId, row.key]
      .some(text => text.toLowerCase().includes(needle));
  });
}

export function mergeSuggestions(rows: TranslationRowData[], edits: Edits): Edits {
  let merged = edits;
  for (const row of rows) {
    if (!row.suggestion || !blank(effectiveTarget(row, merged))) continue;
    merged = setEdit(merged, row, row.suggestion);
  }
  return merged;
}

export function editsToRows(edits: Edits): TranslationApplyRow[] {
  return Object.entries(edits).filter(([, edit]) => !blank(edit.target))
    .map(([key, edit]) => ({ key, source: edit.source, target: edit.target, status: '' }));
}

export function importedEdits(results: TranslationApplyRow[], edits: Edits): Edits {
  const merged = { ...edits };
  for (const row of results) if (row.status === 'applied') merged[row.key] = { source: row.source, target: row.target };
  return merged;
}

export function settledKeys(results: TranslationApplyRow[], sent: Edits): Set<string> {
  const settled = new Set<string>();
  for (const row of results) {
    if ((row.status === 'applied' || row.status === 'unchanged') && sent[row.key]?.target === row.target) settled.add(row.key);
  }
  return settled;
}
