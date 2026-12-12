import type { ReactNode } from 'react';
import { useReadOnly } from '../readOnlyContext';
import { FieldControl } from './FieldControls';
import { LINK_TARGETS } from './linkTargets';
import { fieldOf, type FieldHint } from './recordModel';
import type { RecordEditor } from './useRecordEditor';

export interface CountedColumn { base: string; label: string; hint?: FieldHint }

// Invariant: every column is one member of the same counted array, so row i of each column sits in the same array element.
// Constraint: an absent array subrecord cannot take an element; it is created from its schema default when it has one (seeded says so), otherwise adding stays off. A subrecord group (group) takes its first element straight from the list.
export default function CountedRows({ editor, list, subrecord, seeded, columns, noun, footer, group = false }: {
  editor: RecordEditor; list: string; subrecord: string; seeded: boolean; columns: CountedColumn[]; noun: string; footer?: ReactNode; group?: boolean;
}) {
  const readOnly = useReadOnly();
  const snap = editor.snap!;
  const count = Math.max(0, ...columns.map(column => snap.counts.get(column.base) ?? 0));
  const present = group || Number(fieldOf(snap, `Authoring\\${subrecord}`)?.value ?? '1') > 0;
  const listPath = `${snap.type}\\${list}`;
  const onSet = (path: string, value: string, label: string) => void editor.setField(path, value, label);
  const add = () => void editor.edit(b => present
    ? b.AddElement(editor.plugin, editor.formKey, listPath, 'Element')
    : b.AddElement(editor.plugin, editor.formKey, `Authoring\\${subrecord}`, ''), true);
  const remove = (index: number) =>
    void editor.edit(b => b.RemoveElement(editor.plugin, editor.formKey, `${listPath}[${index}]`), true);
  const rows: ReactNode[] = [];
  for (let index = 0; index < count; index++) {
    rows.push(
      <div key={index} className="rec-table-row" role="group" aria-label={`${noun} ${index + 1}`}>
        <span className="rec-label">{noun} {index + 1}</span>
        {columns.map(column => {
          const field = fieldOf(snap, column.base, index);
          const target = LINK_TARGETS[snap.type]?.[column.base];
          const hint = target ? { refTypes: target, ...column.hint } : column.hint;
          const title = `${noun} ${index + 1} ${column.label.toLowerCase()}`;
          return field ? (
            <label key={column.base}><span className="rec-muted">{column.label}</span>{' '}
              <FieldControl field={field} title={title} hint={hint} readOnly={readOnly} onSet={onSet} />
            </label>
          ) : null;
        })}
        <button type="button" className="sidebar-action-btn" disabled={readOnly} aria-label={`Remove ${noun.toLowerCase()} ${index + 1}`}
          onClick={() => remove(index)}>Remove</button>
      </div>);
  }
  return (
    <div className="rec-table">
      {count === 0 && <span className="rec-muted">No {noun.toLowerCase()} entries yet.</span>}
      {rows}
      {footer}
      {!present && !seeded && <span className="rec-muted">This record has no {noun.toLowerCase()} list, and this screen can only add to one that exists.</span>}
      <button type="button" className="sidebar-action-btn" disabled={readOnly || (!present && !seeded)} onClick={add}>Add {noun.toLowerCase()}</button>
    </div>
  );
}
