export type SorterStyle = 'bracket' | 'icon_braces' | 'icon_parens';

export const SORTER_STYLES: ReadonlyArray<{ id: SorterStyle; label: string }> = [
  { id: 'bracket', label: 'Text tag  [Pistol] Name' },
  { id: 'icon_braces', label: 'Icon tag  {Pistol} Name' },
  { id: 'icon_parens', label: 'Icon tag  (Pistol) Name' },
];

export const DEFAULT_PATCH_NAME = 'ItemSorter.esp';
export const SUCCESS_PREFIX = 'Sorter patch ';
export const DISPLAY_LIMIT = 1000;

export interface SorterPreviewRow {
  key: string;
  type: string;
  editorId: string;
  oldName: string;
  newName: string;
  rule: string;
  status: string;
  reason: string;
}

export interface SorterPreview {
  patch: string;
  style: string;
  counts: Record<string, number>;
  truncated: boolean;
  rows: SorterPreviewRow[];
}

export function normalizePatchName(raw: string): string {
  const name = raw.trim();
  if (!name) return '';
  return /\.(esp|esm|esl)$/i.test(name) ? name : `${name}.esp`;
}

export function parsePreview(raw: string): SorterPreview {
  const value = JSON.parse(raw) as Partial<SorterPreview>;
  return {
    patch: String(value.patch ?? ''),
    style: String(value.style ?? ''),
    counts: value.counts ?? {},
    truncated: value.truncated === true,
    rows: Array.isArray(value.rows) ? value.rows : [],
  };
}

export const plannedRows = (preview: SorterPreview) => preview.rows.filter(row => row.status === 'planned');

export const reportedRows = (preview: SorterPreview) => preview.rows.filter(row => row.status !== 'planned');

export function matchesFilter(row: SorterPreviewRow, filter: string): boolean {
  const needle = filter.trim().toLowerCase();
  if (!needle) return true;
  return [row.editorId, row.oldName, row.newName, row.rule, row.type].some(text => text.toLowerCase().includes(needle));
}
