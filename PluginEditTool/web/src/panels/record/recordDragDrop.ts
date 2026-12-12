import type { ConflictFieldRow, ConflictMatrix } from '../../core/backend';
import { isAuthoring, readOnlyReason } from './recordFieldGroups';

export interface CellDrag { field: string; col: number }

let dragged: CellDrag | null = null;
export const startCellDrag = (d: CellDrag) => { dragged = d; };
export const endCellDrag = () => { dragged = null; };
export const draggedCell = () => dragged;

export const canDropOn = (field: string, col: number) => dragged !== null && dragged.field === field && dragged.col !== col;

export const RECORD_DRAG_MIME = 'application/x-gardentools-record';

export interface RecordDrag { path: string; key: string }

let draggedRec: RecordDrag | null = null;
export const startRecordDrag = (d: RecordDrag) => { draggedRec = d; };
export const endRecordDrag = () => { draggedRec = null; };
export const draggedRecord = () => draggedRec;

export const isRefLeaf = (r: ConflictFieldRow) => !r.HasChildren && r.EditKind === 'Ref';
export const canDropRecordOn = (r: ConflictFieldRow) => draggedRec !== null && isRefLeaf(r);

export const recordSignature = (key: string) => /\[([A-Z0-9_]{4}):/.exec(key)?.[1] ?? null;

export type RecordDropPlan = { kind: 'refuse'; reason: string } | { kind: 'ref' };

export function planRecordDrop(matrix: ConflictMatrix, row: ConflictFieldRow, to: number, writable: boolean[], rec: RecordDrag): RecordDropPlan {
  const plugin = matrix.Plugins[to];
  if (!isRefLeaf(row)) return { kind: 'refuse', reason: 'Only a FormID field accepts a dragged record.' };
  if (!writable[to]) return { kind: 'refuse', reason: `${plugin} is read-only. Copy the record as an override into a patch first.` };
  const ro = readOnlyReason(row, to, plugin, writable[to]);
  if (ro) return { kind: 'refuse', reason: ro.text };
  const sig = recordSignature(rec.key);
  const allowed = (row.RefTypes ?? '').split(',').map(t => t.trim()).filter(Boolean);
  if (sig && allowed.length && !allowed.includes(sig)) {
    return { kind: 'refuse', reason: `${row.DisplayLabel || row.Field} takes ${allowed.join(', ')} records, not ${sig}.` };
  }
  return { kind: 'ref' };
}

export async function resolveRecordFormKey(rec: RecordDrag): Promise<string> {
  const app = window.chrome?.webview?.hostObjects?.appInterop;
  if (!app) throw new Error('Record bridge unavailable.');
  const formKey = await app.OpenRecord(rec.path);
  if (!formKey) throw new Error(`Couldn't resolve a FormKey for ${rec.key}.`);
  return formKey;
}

export type DropPlan =
  | { kind: 'refuse'; reason: string }
  | { kind: 'authoring' }
  | { kind: 'fields'; rows: ConflictFieldRow[]; missing: number };

const usable = (r: ConflictFieldRow, to: number, plugin: string, writable: boolean, from: number) => {
  const v = r.Values[from] ?? '';
  return v !== '' && !v.startsWith('<opaque') && v !== (r.Values[to] ?? '')
    && !readOnlyReason(r, to, plugin, writable);
};

const missingEntry = (r: ConflictFieldRow, parent: ConflictFieldRow, to: number) =>
  r.Editable?.[to] === false && (r.Values[to] ?? '') === '' && /\[\d+\]/.test(r.Field.slice(parent.Field.length));

export function planDrop(matrix: ConflictMatrix, row: ConflictFieldRow, from: number, to: number, writable: boolean[]): DropPlan {
  const plugin = matrix.Plugins[to];
  if (!writable[to]) return { kind: 'refuse', reason: `${plugin} is read-only. Copy the record as an override into a patch first.` };
  if (isAuthoring(row)) {
    return (row.Values[from] ?? '') === '' ? { kind: 'refuse', reason: 'Nothing to copy: the source is empty.' } : { kind: 'authoring' };
  }
  if (!row.HasChildren) {
    const v = row.Values[from] ?? '';
    if (v === '') return { kind: 'refuse', reason: 'Nothing to copy: the source value is empty.' };
    if (v.startsWith('<opaque')) return { kind: 'refuse', reason: 'Opaque values cannot be copied.' };
    const ro = readOnlyReason(row, to, plugin, writable[to]);
    return ro ? { kind: 'refuse', reason: ro.text } : { kind: 'fields', rows: [row], missing: 0 };
  }
  const at = matrix.Rows.indexOf(row);
  const rows: ConflictFieldRow[] = [];
  let missing = 0;
  for (let i = at + 1; i < matrix.Rows.length && matrix.Rows[i].Level > row.Level; i++) {
    const r = matrix.Rows[i];
    if (r.HasChildren || !usable(r, to, plugin, writable[to], from)) continue;
    if (missingEntry(r, row, to)) missing++;
    else rows.push(r);
  }
  if (rows.length) return { kind: 'fields', rows, missing };
  return { kind: 'refuse', reason: missing
    ? `${plugin} has fewer list entries here, so ${missing} value(s) have nowhere to go. Add the entries first, or copy the whole subrecord from Raw / Advanced.`
    : 'Nothing to copy: every value already matches or cannot be written.' };
}
