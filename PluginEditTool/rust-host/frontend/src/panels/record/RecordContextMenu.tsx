import { ClipboardCopy, Copy, Link2, Minus, Pencil, Save, Trash2, Box, GitCompare as GitCompareIcon } from 'lucide-react';
import type { ConflictFieldRow, ConflictMatrix, ElementActions } from '../../core/backend';
import type { useRecordActions } from './recordActions';
import { keepInViewport } from '../../core/overlay';
import { unavailableReason } from '../../core/unportedMethods';
import { CopyRecordItems, ElementAddItems, ElementStructureItems, PluginToolItems, type MenuContext } from './RecordContextSections';

function BulkItems({ context }: { context: MenuContext }) {
  const { menu } = context;
  const { copyElementToSelected, copyAllToSelected, removeElementFromSelected, bulkTargetsFor, selectedCount } = context.actions;
  const bulkTargets = bulkTargetsFor(menu.col);
  const bulkPath = menu.row.Field.startsWith('Authoring\\');
  const bulkEnabled = bulkPath && selectedCount > 1 && bulkTargets.length > 0;
  const bulkTitle = !bulkPath ? 'Only subrecord elements (Authoring\\SIG or Authoring\\SIG[n]) can be used on other records'
    : 'Select at least two records, with at least one besides this record, to use this';
  const multiEnabled = selectedCount > 1 && bulkTargets.length > 0;
  return (
    <>
      <button disabled={!bulkEnabled} title={bulkEnabled ? undefined : bulkTitle}
        onClick={() => copyElementToSelected(menu.col, menu.row)}><Copy size={13} /> Copy to selected records</button>
      <button disabled={!multiEnabled} title={multiEnabled ? 'Copy every subrecord of this record to the other selected records' : 'Select at least two records to use this'}
        onClick={() => copyAllToSelected(menu.col)}><Copy size={13} /> Copy multiple to selected records</button>
      <button className="rv-danger" disabled={!bulkEnabled} title={bulkEnabled ? undefined : bulkTitle}
        onClick={() => removeElementFromSelected(menu.col, menu.row)}><Minus size={13} /> Remove from selected records</button>
    </>
  );
}

export default function RecordContextMenu({
  menu, matrix, elementActions, actions, onEdit, onEditConditions, onShowTab,
}: {
  menu: { x: number; y: number; row: ConflictFieldRow; col: number };
  matrix: ConflictMatrix;
  elementActions: ElementActions | null;
  actions: ReturnType<typeof useRecordActions>;
  onEdit: (row: ConflictFieldRow, col: number) => void;
  onEditConditions: (plugin: string, path: string) => void;
  onShowTab: (tab: 'conflicts' | 'references') => void;
}) {
  const { savePlugin, deleteRecord, changeReferencingRecords, copyText, recalculateBounds } = actions;
  const context = { menu, matrix, actions };
  const noRepoint = unavailableReason('backend', 'ChangeReferencingRecords');
  return (
    <div className="rv-context" ref={keepInViewport} style={{ left: menu.x, top: menu.y }} onClick={e => e.stopPropagation()}>
      {!menu.row.HasChildren && menu.row.Editable?.[menu.col] !== false && (
        <button onClick={() => onEdit(menu.row, menu.col)}><Pencil size={13} /> Edit value <span className="rv-key">F2</span></button>
      )}

      <ElementAddItems context={context} elementActions={elementActions} onEditConditions={onEditConditions} />
      <BulkItems context={context} />
      <ElementStructureItems context={context} elementActions={elementActions} />

      <div className="rv-context-sep" />
      <CopyRecordItems context={context} />
      <div className="rv-context-sep" />
      <button onClick={() => onShowTab('conflicts')}>
        <GitCompareIcon size={13} /> Compare...
      </button>
      <button onClick={() => onShowTab('references')}>
        <Link2 size={13} /> Referenced By
      </button>
      <button disabled={!!noRepoint} title={noRepoint} onClick={() => changeReferencingRecords()}><Link2 size={13} /> Change referencing records...</button>
      <div className="rv-context-sep" />
      <div className="rv-context-label">Copy to clipboard</div>
      <button onClick={() => copyText('path', menu.row.Field)}><ClipboardCopy size={13} /> Path</button>
      <button onClick={() => copyText('value', menu.row.Values[menu.col] ?? '')}><ClipboardCopy size={13} /> Value <span className="rv-key">Ctrl+C</span></button>
      <button onClick={() => copyText('FormKey', matrix.FormKey)}><ClipboardCopy size={13} /> FormKey</button>
      <button onClick={() => copyText('signature', matrix.Type)}><ClipboardCopy size={13} /> Signature</button>
      <div className="rv-context-sep" />
      <button onClick={() => recalculateBounds(menu.col)}
        title="Measure this record's model and write matching object bounds"><Box size={13} /> Recalculate bounds from model</button>
      <button onClick={() => savePlugin(menu.col)}><Save size={13} /> Save "{matrix.Plugins[menu.col]}" <span className="rv-key">Ctrl+S</span></button>
      <button className="rv-danger" onClick={() => deleteRecord(menu.col)}
        title={`Remove this record from ${matrix.Plugins[menu.col]}`}><Trash2 size={13} /> Remove</button>
      <div className="rv-context-sep" />
      <PluginToolItems context={context} />
    </div>
  );
}
