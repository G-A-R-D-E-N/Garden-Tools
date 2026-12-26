import { useState, type ReactNode } from 'react';
import type { Backend } from '../../core/backend';
import RecordPicker from '../../panels/record/RecordPicker';
import { readFieldValue } from '../../panels/record/recordUndo';
import { useReadOnly } from '../readOnlyContext';
import { FieldControl } from './FieldControls';
import { isRequiredLink, LINK_TARGETS } from './linkTargets';
import { fieldOf, type FieldHint } from './recordModel';
import type { RecordEditor } from './useRecordEditor';

export interface CountedColumn { base: string; label: string; hint?: FieldHint }

// Invariant: every column is one member of the same counted array, so row i of each column sits in the same array element.
// Constraint: an absent array subrecord cannot take an element; it is created from its schema default when it has one (seeded says so), otherwise adding stays off. A subrecord group (group) takes its first element straight from the list.
export default function CountedRows({ editor, list, subrecord, seeded, columns, noun, footer, group = false }: {
  editor: RecordEditor; list: string; subrecord: string; seeded: boolean; columns: CountedColumn[]; noun: string; footer?: ReactNode; group?: boolean;
}) {
  const readOnly = useReadOnly();
  const [picking, setPicking] = useState(false);
  const [adding, setAdding] = useState(false);
  const snap = editor.snap!;
  const count = Math.max(0, ...columns.map(column => snap.counts.get(column.base) ?? 0));
  const present = group || Number(fieldOf(snap, `Authoring\\${subrecord}`)?.value ?? '1') > 0;
  const listPath = `${snap.type}\\${list}`;
  const onSet = (path: string, value: string, label: string) => void editor.setField(path, value, label);
  const required = columns.find(column => isRequiredLink(snap.type, column.base));
  const hintOf = (column: CountedColumn) => {
    const target = LINK_TARGETS[snap.type]?.[column.base];
    return target ? { refTypes: target, ...column.hint } : column.hint;
  };
  const [addPath, template] = present ? [listPath, 'Element'] : [`Authoring\\${subrecord}`, ''];
  const append = (b: Backend) => b.AddElement(editor.plugin, editor.formKey, addPath, template);
  const addPicked = async (base: string, target: string) => {
    setAdding(true);
    await editor.edit(async b => {
      // Constraint: the snapshot may be stale, so the new element's index is read before appending.
      const counted = await readFieldValue(editor.plugin, editor.formKey, `${snap.type}\\${base}\\Count`);
      // Constraint: an unreadable list has no Count row, and assuming it is empty would overwrite its first entry.
      if (!counted && await readFieldValue(editor.plugin, editor.formKey, `${snap.type}\\${base}[0]`)) {
        throw new Error('This list has an entry that cannot be read, so nothing was added.');
      }
      // Constraint: a non-nullable link must not stay NULL, so the element and its link are one host edit.
      await b.AddLinkedElement(editor.plugin, editor.formKey, addPath, template, `${snap.type}\\${base}`, Number(counted ?? 0), target);
    }, true);
    setAdding(false);
  };
  const add = () => {
    if (required) setPicking(true);
    else void editor.edit(append, true);
  };
  const remove = (index: number) =>
    void editor.edit(b => b.RemoveElement(editor.plugin, editor.formKey, `${listPath}[${index}]`), true);
  const rows: ReactNode[] = [];
  for (let index = 0; index < count; index++) {
    rows.push(
      <div key={index} className="rec-table-row" role="group" aria-label={`${noun} ${index + 1}`}>
        <span className="rec-label">{noun} {index + 1}</span>
        {columns.map(column => {
          const field = fieldOf(snap, column.base, index);
          const hint = hintOf(column);
          const title = `${noun} ${index + 1} ${column.label.toLowerCase()}`;
          // Constraint: a link control renders its record picker inline, and a label around it would reopen the picker on every pick.
          const Cell = field?.isRef ? 'span' : 'label';
          return field ? (
            <Cell key={column.base}><span className="rec-muted">{column.label}</span>{' '}
              <FieldControl field={field} title={title} hint={hint} readOnly={readOnly} onSet={onSet} />
            </Cell>
          ) : null;
        })}
        <button type="button" className="sidebar-action-btn" disabled={readOnly || adding} aria-label={`Remove ${noun.toLowerCase()} ${index + 1}`}
          onClick={() => remove(index)}>Remove</button>
      </div>);
  }
  return (
    <div className="rec-table">
      {count === 0 && <span className="rec-muted">No {noun.toLowerCase()} entries yet.</span>}
      {rows}
      {footer}
      {!present && !seeded && <span className="rec-muted">This record has no {noun.toLowerCase()} list, and this screen can only add to one that exists.</span>}
      <button type="button" className="sidebar-action-btn" disabled={readOnly || adding || (!present && !seeded)} onClick={add}>Add {noun.toLowerCase()}</button>
      {picking && required && (
        <RecordPicker title={`${required.label} for the new ${noun.toLowerCase()}`} refType={hintOf(required)?.refTypes ?? null}
          refTypes={hintOf(required)?.refTypes ?? null} onClose={() => setPicking(false)}
          onPick={formKey => { setPicking(false); void addPicked(required.base, formKey); }} />
      )}
    </div>
  );
}
