import { useRef, useState } from 'react';
import type { ConflictMatrix, BulkTarget } from '../../core/backend';
import { useRecordActions } from './recordActions';
import { RecordStatusBar } from './RecordViewPanels';
import { WorkspaceHeader, type GridCtx } from './RecordViewWorkspace';
import type { RecordUndo } from './RecordViewModel';
import { useRecordScans } from './useRecordScans';
import { jumpToRecordTarget } from './inspectorBus';
import { useConflictSummary, useRecordFilters, useRecordRows } from './useRecordRows';
import {
  useCellEdit, useCompareColumns, useGridJump, useHeaderActions, usePopups, useRecordMenu, useRecordStatus,
  useRecordTab, type RecordTab,
} from './useRecordViewState';
import { createDropActions, createFieldWriter, renderCellEditor, type FieldEditContext } from './recordFieldEdits';
import { useRecordHotkeys } from './useRecordHotkeys';
import RecordTabBar from './RecordTabBar';
import RecordGridTab from './RecordGridTab';
import RecordTabPanels from './RecordTabPanels';
import RecordPopups, { RecordNotice } from './RecordPopups';
import './RecordView.css';

export type { RecordTab };

export default function RecordView(
  { matrix, plugin, onReload, onOpenRecord, activeTab: externalTab, onTabChange, highlightField,
    highlightSeq, onPluginsChanged, selectedRecords, selectedTypes, setErrorStr, recordUndo: undo }: {
    matrix: ConflictMatrix; plugin: string;
    onReload: () => Promise<void>;
    onOpenRecord?: (formKey: string, plugin: string) => void;
    activeTab?: RecordTab;
    onTabChange?: (t: RecordTab) => void;
    highlightField?: string;
    highlightSeq?: number;
    onPluginsChanged?: () => void;
    selectedRecords?: BulkTarget[]; selectedTypes?: string[]; setErrorStr?: (message: string) => void;
    recordUndo: RecordUndo;
  }
) {
  const [recordTab, setRecordTab] = useRecordTab(externalTab, onTabChange);
  const filters = useRecordFilters();
  const popups = usePopups();
  const cell = useCellEdit();
  const [prevFormKey, setPrevFormKey] = useState(matrix.FormKey);
  const gridRef = useRef<HTMLDivElement>(null);
  const rootRef = useRef<HTMLDivElement>(null);

  const scans = useRecordScans(matrix.FormKey, recordTab, matrix);
  const { status, setStatus, undoRef } = useRecordStatus(undo);
  const compare = useCompareColumns(matrix);
  const menus = useRecordMenu(matrix, setStatus);
  const { menu, setMenu, openMenu, editablePlugins } = menus;

  if (prevFormKey !== matrix.FormKey) {
    setPrevFormKey(matrix.FormKey);
    filters.setSectionOpen({}); popups.setNotice(null);
    compare.setAnchors(null); cell.setEdit(null);
  }

  const { flashSeq, rowKey } = useGridJump({
    matrix, highlightField, highlightSeq, filters, showGrid: () => setRecordTab('grid'), gridRef,
  });
  const { viewRows, rows, items, hiddenEmpty, emptyCount, label, isCollapsed, toggle } = useRecordRows(matrix, filters);
  const summary = useConflictSummary(matrix);
  const { winnerIdx, writable, conflictLeafRows, blankRows } = summary;

  const actions = useRecordActions({
    matrix, editablePlugins, closeMenu: () => setMenu(null), setStatus, onReload, onPluginsChanged, selected: selectedRecords, selectedTypes, setErrorStr, onOpenRecord,
    onStructureChanged: formKey => undoRef.current.dropRecord(formKey),
  });
  const fieldContext: FieldEditContext = {
    matrix, writable, cell, popups, closeMenu: () => setMenu(null), setStatus, undo, invalidate: scans.invalidate, onReload,
  };
  const writer = createFieldWriter(fieldContext);
  const { startEdit, writeField, commitEdit } = writer;
  const { dropCopy, dropRecord } = createDropActions(fieldContext, writer, actions.copyElementToPlugin);
  const { headerActions, copyWinnerAsOverride } = useHeaderActions(matrix, winnerIdx, editablePlugins, actions);

  const ctx: GridCtx = {
    matrix, visibleCols: compare.visibleCols, winnerIdx, writable, label, startEdit, rowKey, isCollapsed, toggle, flashSeq,
    renderEditor: (r, ci) => renderCellEditor(r, ci, cell, commitEdit),
    isEditing: (r, ci) => !!cell.edit && cell.edit.field === r.Field && cell.edit.col === ci,
    openMenu: (e, r, col) => { e.preventDefault(); e.stopPropagation(); openMenu({ x: e.clientX, y: e.clientY, row: r, col }); },
    writeField: (r, col, value) => void writeField(r, col, value),
    dropCopy: (r, from, to) => void dropCopy(r, from, to),
    dropRecord: (r, to, rec) => void dropRecord(r, to, rec),
  };

  const modalOpen = popups.picker !== null || popups.conditions !== null || menu !== null;
  useRecordHotkeys(
    { matrix, plugin, winnerIdx, writable, actions, openMenu, setNotice: popups.setNotice, setStatus, writeField },
    { rootRef, undoRef, modalOpen },
  );

  const conflictCount = conflictLeafRows.length;
  const recordChanged = async () => { undo.dropRecord(matrix.FormKey); await onReload(); };

  return (
    <div className="rv-container" ref={rootRef}>
      <RecordTabBar matrix={matrix} tab={{ current: recordTab, set: setRecordTab }}
        counts={{ fields: viewRows.length, conflicts: conflictCount, references: scans.refBy?.length, empty: emptyCount }}
        filters={filters} undo={undo} headerActions={headerActions} />

      <WorkspaceHeader
        matrix={matrix}
        anchors={compare.anchors}
        onAnchorsChange={compare.setAnchors}
        compareOnly={compare.compareOnly}
        onCompareOnlyChange={compare.setCompareOnly}
        showCompare={recordTab === 'conflicts'}
        actions={[]}
        onOpenRecord={(fk, pl) => onOpenRecord?.(fk, pl)}
      />

      <RecordGridTab active={recordTab === 'grid'} ctx={ctx} plugin={plugin} filters={filters} items={items}
        expandable={rows.some(r => r.HasChildren)} editablePlugins={editablePlugins} gridRef={gridRef}
        onRecordChanged={recordChanged} onReload={onReload} />

      <RecordTabPanels tab={recordTab} ctx={ctx} plugin={plugin} viewRows={viewRows} summary={summary}
        compare={compare} scans={scans} onOpenRecord={onOpenRecord} onRecordChanged={recordChanged} />

      <RecordNotice popups={popups} onCopyOverride={copyWinnerAsOverride} />

      <RecordStatusBar
        formKey={matrix.FormKey}
        problems={scans.problems}
        problemsError={scans.errors.problems}
        blanks={blankRows.length}
        conflicts={conflictCount}
        hiddenEmpty={recordTab === 'grid' ? hiddenEmpty : 0}
        status={status}
        onBlankClick={() => blankRows[0] && jumpToRecordTarget(`field:${blankRows[0].Field}`)}
      />

      <RecordPopups matrix={matrix} menus={menus} popups={popups} actions={actions}
        onEdit={startEdit} onShowTab={setRecordTab} onPick={(row, col, fk) => { commitEdit(row, col, fk); }}
        onConditionsSaved={async msg => { setStatus(msg); undo.dropRecord(matrix.FormKey); scans.invalidate(); await onReload(); }} />
    </div>
  );
}
