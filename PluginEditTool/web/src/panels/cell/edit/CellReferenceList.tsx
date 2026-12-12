import { useMemo, useState } from 'react';
import type { CellPlacedReference } from '../../../core/backend';
import { CellCollapsible } from './CellPropertiesPanel';
import { REF_COLUMNS, sortReferences, statusText, type RefColumn, type SortDir } from './cellReferenceRows';

export default function CellReferenceList({ references, selectedKey, onSelect }: {
  references: readonly CellPlacedReference[];
  selectedKey: string | null;
  onSelect: (ref: CellPlacedReference) => void;
}) {
  const [column, setColumn] = useState<RefColumn>('formId');
  const [dir, setDir] = useState<SortDir>('asc');
  const rows = useMemo(() => sortReferences(references, column, dir), [references, column, dir]);

  const sortBy = (next: RefColumn) => {
    if (next === column) setDir(d => (d === 'asc' ? 'desc' : 'asc'));
    else { setColumn(next); setDir('asc'); }
  };

  return (
    <CellCollapsible storageKey="cell.section.refs" title={`References (${references.length})`}>
      {references.length === 0 ? (
        <div className="cell-suggest-empty">Load a cell to list its references.</div>
      ) : (
        <div className="cell-ref-table-wrap">
          <table className="cell-ref-table">
            <thead>
              <tr>
                {REF_COLUMNS.map(col => (
                  <th key={col.key} aria-sort={col.key === column ? (dir === 'asc' ? 'ascending' : 'descending') : 'none'}>
                    <button type="button" className="cell-ref-sort" onClick={() => sortBy(col.key)}>
                      {col.label}{col.key === column ? (dir === 'asc' ? ' ▲' : ' ▼') : ''}
                    </button>
                  </th>
                ))}
              </tr>
            </thead>
            <tbody>
              {rows.map(ref => (
                <tr
                  key={ref.formKey}
                  className={ref.formKey === selectedKey ? 'selected' : undefined}
                  aria-selected={ref.formKey === selectedKey}
                  onClick={() => onSelect(ref)}
                >
                  <td title={ref.formKey}>{ref.formKey}</td>
                  <td>{ref.editorId ?? ''}</td>
                  <td title={ref.baseFormKey}>{ref.baseEditorId || ref.baseFormKey}</td>
                  <td>{ref.recordType}</td>
                  <td>{statusText(ref)}</td>
                  <td title={ref.layer ?? undefined}>{ref.layerEditorId || ref.layer || ''}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      )}
    </CellCollapsible>
  );
}
