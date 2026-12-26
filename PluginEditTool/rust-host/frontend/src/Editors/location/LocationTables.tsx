import { useState } from 'react';
import { useReadOnly } from '../readOnlyContext';
import { FieldControl } from '../record/FieldControls';
import { fieldOf, listOf, type Field } from '../record/recordModel';
import { useLabel } from '../record/useLabel';
import type { RecordEditor } from '../record/useRecordEditor';
import { rebuildSummary, type RebuildResult, type RefTable } from './locationData';

function RefCell({ field, title }: { field: Field; title: string }) {
  const label = useLabel(field.value);
  return <span className="rec-ref-label" aria-label={title} title={field.value}>{label}</span>;
}

// Invariant: every column of a table is one member of the same packed list, so row i of each column is one entry.
export function RefTables({ editor, tables }: { editor: RecordEditor; tables: RefTable[] }) {
  const snap = editor.snap!;
  const noop = () => undefined;
  return (
    <>
      {tables.map(table => {
        const count = Math.max(0, ...table.columns.map(c => Math.max(snap.counts.get(c.base) ?? 0, listOf(snap, c.base).length)));
        return (
          <div key={table.title} className="rec-table" role="group" aria-label={table.title}>
            <h4>{table.title}</h4>
            {count === 0 && <span className="rec-muted">None.</span>}
            {Array.from({ length: count }, (_, index) => (
              <div key={index} className="rec-table-row" role="group" aria-label={`${table.title} ${index + 1}`}>
                <span className="rec-label">{index + 1}</span>
                {table.columns.map(column => {
                  const field = fieldOf(snap, column.base, index);
                  const title = `${table.title} ${index + 1} ${column.label.toLowerCase()}`;
                  if (!field) return null;
                  return (
                    <span key={column.base}><span className="rec-muted">{column.label}</span>{' '}
                      {field.isRef ? <RefCell field={field} title={title} />
                        : <FieldControl field={field} title={title} hint={{ readonly: true }} readOnly onSet={noop} />}
                    </span>
                  );
                })}
              </div>
            ))}
          </div>
        );
      })}
    </>
  );
}

export function RebuildBar({ editor }: { editor: RecordEditor }) {
  const readOnly = useReadOnly();
  const [summary, setSummary] = useState('');
  const [busy, setBusy] = useState(false);
  const rebuild = async () => {
    setBusy(true);
    setSummary('');
    const out: { result?: RebuildResult } = {};
    await editor.edit(async b => {
      const raw = await b.RebuildLocationRefs(editor.plugin);
      out.result = (typeof raw === 'string' ? JSON.parse(raw) : raw) as RebuildResult;
    }, true);
    if (out.result) setSummary(rebuildSummary(editor.plugin, out.result));
    setBusy(false);
  };
  return (
    <div className="rec-newbar">
      <button type="button" className="sidebar-action-btn" disabled={readOnly || busy} onClick={() => void rebuild()}>
        Rebuild from references
      </button>
      <span className="rec-muted">Recomputes the reference lists of every location that {editor.plugin} touches.</span>
      {summary && <span role="status">{summary}</span>}
    </div>
  );
}
