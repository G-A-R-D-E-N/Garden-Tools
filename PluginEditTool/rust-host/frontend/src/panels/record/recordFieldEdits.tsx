import type { ConflictFieldRow, ConflictMatrix } from '../../core/backend';
import { back } from './recordActions';
import { ScalarEditor } from './RecordViewPanels';
import {
  errorText, isModelPathField, planDrop, planRecordDrop, readFieldValue, readOnlyReason,
  refreshBoundsAfterModelEdit, resolveRecordFormKey,
  type RecordDrag, type RecordUndo,
} from './RecordViewModel';
import type { useCellEdit, usePopups } from './useRecordViewState';

export interface FieldEditContext {
  matrix: ConflictMatrix;
  writable: boolean[];
  cell: ReturnType<typeof useCellEdit>;
  popups: ReturnType<typeof usePopups>;
  closeMenu: () => void;
  setStatus: (status: string) => void;
  undo: RecordUndo;
  invalidate: () => void;
  onReload: () => Promise<void>;
}

export function createFieldWriter({ matrix, writable, cell, popups, closeMenu, setStatus, undo, invalidate, onReload }: FieldEditContext) {
  const { setEdit, editVal, setEditVal } = cell;
  const { setPicker, setNotice } = popups;

  const startEdit = (r: ConflictFieldRow, col: number) => {
    closeMenu();
    if (r.HasChildren) return;
    const ro = readOnlyReason(r, col, matrix.Plugins[col], writable[col]);
    if (ro) { setNotice(ro); return; }
    setNotice(null);
    if (r.EditKind === 'Ref') { setPicker({ row: r, col }); return; }
    setEdit({ field: r.Field, col });
    setEditVal(r.Values[col] ?? '');
  };

  const setOne = async (b: NonNullable<ReturnType<typeof back>>, r: ConflictFieldRow, col: number, value: string) => {
    const before = await readFieldValue(matrix.Plugins[col], matrix.FormKey, r.Field).catch(() => null);
    const saved = await b.SetField(matrix.Plugins[col], matrix.FormKey, r.Field, value) as unknown;
    await undo.record({
      plugin: matrix.Plugins[col], formKey: matrix.FormKey, field: r.Field,
      label: r.DisplayLabel || r.Field, before, after: value,
    });
    if (typeof saved === 'string') return saved;
    const message = (saved as { message?: unknown } | null)?.message;
    return typeof message === 'string' ? message : 'Saved.';
  };

  const writeField = async (r: ConflictFieldRow, col: number, value: string) => {
    const b = back();
    if (!b) return;
    setStatus('Saving…');
    try {
      let message = await setOne(b, r, col, value);
      if (isModelPathField(r.Field) && value.trim()) {
        const bounds = await refreshBoundsAfterModelEdit(matrix.Plugins[col], matrix.FormKey).catch(e => `Object bounds were not updated: ${errorText(e)}`);
        if (bounds) message = `${message} ${bounds}`;
      }
      setStatus(message);
      invalidate();
      await onReload();
    } catch (e) { setStatus('Edit failed: ' + errorText(e)); }
  };

  const commitEdit = async (r: ConflictFieldRow, col: number, value = editVal) => {
    setEdit(null);
    if (readOnlyReason(r, col, matrix.Plugins[col], writable[col])) return;
    if (value === (r.Values[col] ?? '')) return;
    await writeField(r, col, value);
  };

  return { startEdit, setOne, writeField, commitEdit };
}

export function createDropActions(
  { matrix, writable, popups, setStatus, invalidate, onReload }: FieldEditContext,
  { setOne, commitEdit }: ReturnType<typeof createFieldWriter>,
  copyElementToPlugin: (from: number, to: number, r: ConflictFieldRow) => Promise<void>,
) {
  const { setNotice } = popups;

  const dropCopy = async (r: ConflictFieldRow, from: number, to: number) => {
    const plan = planDrop(matrix, r, from, to, writable);
    if (plan.kind === 'refuse') { setNotice({ kind: 'refused', text: plan.reason }); return; }
    setNotice(null);
    if (plan.kind === 'authoring') { await copyElementToPlugin(from, to, r); return; }
    const b = back();
    if (!b) return;
    setStatus('Copying…');
    const failed: string[] = [];
    for (const x of plan.rows) {
      try { await setOne(b, x, to, x.Values[from] ?? ''); }
      catch (e) { failed.push(`${x.DisplayLabel || x.Field}: ${errorText(e)}`); }
    }
    setStatus(`Copied ${plan.rows.length - failed.length} of ${plan.rows.length} value(s) into ${matrix.Plugins[to]}.`
      + (failed.length ? ` ${failed.length} failed: ${failed[0]}` : '')
      + (plan.missing ? ` ${plan.missing} value(s) skipped: ${matrix.Plugins[to]} has fewer list entries here.` : ''));
    invalidate();
    await onReload();
  };

  const dropRecord = async (r: ConflictFieldRow, to: number, rec: RecordDrag) => {
    const plan = planRecordDrop(matrix, r, to, writable, rec);
    if (plan.kind === 'refuse') { setNotice({ kind: 'refused', text: plan.reason }); return; }
    setNotice(null);
    let formKey: string;
    try { formKey = await resolveRecordFormKey(rec); }
    catch (e) { setStatus('Drop failed: ' + errorText(e)); return; }
    await commitEdit(r, to, formKey);
  };

  return { dropCopy, dropRecord };
}

export function renderCellEditor(
  r: ConflictFieldRow, ci: number,
  { editVal, setEditVal, setEdit }: FieldEditContext['cell'],
  commitEdit: ReturnType<typeof createFieldWriter>['commitEdit'],
) {
  if (r.Presentation) {
    return <ScalarEditor presentation={r.Presentation} value={editVal} onValue={setEditVal}
      onCommit={v => commitEdit(r, ci, v)} onCancel={() => setEdit(null)} />;
  }
  if (r.EditKind === 'Bool' || (r.EditKind === 'Enum' && r.EnumOptions && r.EnumOptions.length > 0)) {
    const options = r.EditKind === 'Bool' ? ['True', 'False'] : r.EnumOptions!;
    return (
      <select className="rv-edit-input" autoFocus value={editVal}
        onChange={e => commitEdit(r, ci, e.target.value)} onBlur={() => setEdit(null)}>
        {options.map(o => <option key={o} value={o}>{o}</option>)}
      </select>
    );
  }
  return (
    <input className="rv-edit-input" autoFocus value={editVal}
      onChange={e => setEditVal(e.target.value)}
      onBlur={() => commitEdit(r, ci)}
      onKeyDown={e => {
        if (e.key === 'Enter') { e.preventDefault(); commitEdit(r, ci); }
        if (e.key === 'Escape') { e.preventDefault(); setEdit(null); }
      }} />
  );
}
