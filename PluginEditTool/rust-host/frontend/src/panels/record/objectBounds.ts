import { getNif, type ConflictMatrix } from '../../core/backend';

export type ObjectBoundsBox = [number, number, number, number, number, number];

export interface ObjectBoundsChange {
  formKey: string;
  editorId: string;
  signature: string;
  model: string;
  before: ObjectBoundsBox | null;
  after: ObjectBoundsBox;
}

export interface ObjectBoundsReport {
  plugin: string;
  applied: boolean;
  changedCount: number;
  unchanged: number;
  skippedCount: number;
  changed: ObjectBoundsChange[];
  skipped: { formKey: string; reason: string }[];
  truncated: boolean;
  written?: number;
  note?: string;
}

const PREVIEW_ROWS = 12;

const box = (b: ObjectBoundsBox | null) => (b ? `(${b.slice(0, 3).join(', ')}) to (${b.slice(3).join(', ')})` : 'none');

const rowName = (c: { formKey: string; editorId?: string; signature?: string }) =>
  `${c.signature ? c.signature + ' ' : ''}${c.editorId || c.formKey}`;

export function objectBoundsSummary(report: ObjectBoundsReport): string {
  const parts: string[] = [];
  if (report.applied) parts.push(`Wrote bounds on ${report.written ?? report.changedCount} record(s) in ${report.plugin}.`);
  else if (report.changedCount === 0) parts.push(`Every measured record in ${report.plugin} already has bounds that match its model.`);
  else parts.push(`${report.changedCount} record(s) in ${report.plugin} have bounds that differ from their model.`);
  if (report.unchanged) parts.push(`${report.unchanged} already match.`);
  if (report.skippedCount) {
    const first = report.skipped[0];
    parts.push(`${report.skippedCount} skipped` + (first ? `, for example ${rowName(first)}: ${first.reason}.` : '.'));
  }
  if (report.note) parts.push(report.note);
  return parts.join(' ');
}

export function objectBoundsPreview(report: ObjectBoundsReport): string {
  const lines = report.changed.slice(0, PREVIEW_ROWS).map(c => `${rowName(c)}: ${box(c.before)} becomes ${box(c.after)}`);
  const more = report.changedCount - lines.length;
  if (more > 0) lines.push(`…and ${more} more`);
  return `${objectBoundsSummary(report)}\n\n${lines.join('\n')}\n\nWrite the new bounds into ${report.plugin}?`;
}

export async function recalculateObjectBounds({ plugin, formKeys, confirm, setStatus }: {
  plugin: string;
  formKeys: string[] | null;
  confirm: (report: ObjectBoundsReport) => Promise<boolean>;
  setStatus: (status: string) => void;
}): Promise<boolean> {
  const nif = getNif();
  if (!nif?.RecalculateObjectBounds) { setStatus('Recalculating bounds needs the desktop app.'); return false; }
  const keys = formKeys ? JSON.stringify(formKeys) : '';
  setStatus('Measuring models…');
  const preview = JSON.parse(await nif.RecalculateObjectBounds(plugin, keys, false)) as ObjectBoundsReport;
  if (preview.changedCount === 0) { setStatus(objectBoundsSummary(preview)); return false; }
  if (!await confirm(preview)) { setStatus('Bounds left as they were.'); return false; }
  const applied = JSON.parse(await nif.RecalculateObjectBounds(plugin, keys, true)) as ObjectBoundsReport;
  setStatus(objectBoundsSummary(applied));
  return applied.applied;
}

// Constraint: matrix fields are schema paths such as STAT\Model or ARMO\MaleWorldModel, with [n] on repeated ones.
export const isModelPathField = (field: string) =>
  /^[A-Z0-9_]{4}\\(Model|MaleWorldModel|FemaleWorldModel)(\[\d+\])?$/.test(field);

export function recordModelPath(matrix: ConflictMatrix, col: number): string {
  if (col < 0) return '';
  const wanted = matrix.Type === 'ARMO' ? ['MaleWorldModel', 'FemaleWorldModel'] : ['Model'];
  for (const name of wanted) {
    const path = `${matrix.Type}\\${name}`;
    const row = matrix.Rows.find(r =>
      (r.Field === path || r.Field.startsWith(`${path}[`)) && (r.Values[col] ?? '').trim() !== '');
    if (row) return row.Values[col].trim();
  }
  return '';
}

export async function refreshBoundsAfterModelEdit(plugin: string, formKey: string): Promise<string | null> {
  const nif = getNif();
  if (!nif?.RecalculateObjectBounds) return null;
  const report = JSON.parse(await nif.RecalculateObjectBounds(plugin, JSON.stringify([formKey]), true)) as ObjectBoundsReport;
  if (report.applied) return `Object bounds now match the new model: ${box(report.changed[0]?.after ?? null)}.`;
  const skipped = report.skipped[0];
  return skipped && !skipped.reason.includes('have no object bounds') ? `Object bounds were not updated: ${skipped.reason}.` : null;
}
