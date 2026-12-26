import { useState } from 'react';
import { DepsTab, FieldsTab, HistoryTab, ReferencesTab, TypedRecordPanel } from './RecordViewPanels';
import { ConflictGroupsTable, ConflictsView, type ConflictLayout, type GridCtx } from './RecordViewWorkspace';
import type { useConflictSummary } from './useRecordRows';
import type { useRecordScans } from './useRecordScans';
import { useStoredChoice, type RecordTab, type useCompareColumns } from './useRecordViewState';
import type { ConflictFieldRow } from '../../core/backend';

export default function RecordTabPanels({ tab, ctx, plugin, viewRows, summary, compare, scans, onOpenRecord, onRecordChanged }: {
  tab: RecordTab;
  ctx: GridCtx;
  plugin: string;
  viewRows: ConflictFieldRow[];
  summary: ReturnType<typeof useConflictSummary>;
  compare: ReturnType<typeof useCompareColumns>;
  scans: ReturnType<typeof useRecordScans>;
  onOpenRecord?: (formKey: string, plugin: string) => void;
  onRecordChanged: () => Promise<void>;
}) {
  const { matrix, winnerIdx, label } = ctx;
  const [conflictLayout, changeLayout] = useStoredChoice<ConflictLayout>('conflictLayout', 'cards');
  const [collapsedGroups, setCollapsedGroups] = useState<Record<number, boolean>>({});
  const [prevFormKey, setPrevFormKey] = useState(matrix.FormKey);
  if (prevFormKey !== matrix.FormKey) {
    setPrevFormKey(matrix.FormKey);
    setCollapsedGroups({});
  }
  return (
    <>
      {tab === 'conflicts' && (
        <ConflictsView
          matrix={matrix}
          rows={summary.conflictLeafRows}
          layout={conflictLayout}
          onLayoutChange={changeLayout}
          anchors={compare.anchors}
          matrixView={<ConflictGroupsTable ctx={ctx} groups={summary.conflictGroups} collapsed={collapsedGroups}
            onToggle={gi => setCollapsedGroups(prev => ({ ...prev, [gi]: !prev[gi] }))} />}
        />
      )}

      {tab === 'references' && <ReferencesTab refBy={scans.refBy} error={scans.errors.refBy} onOpenRecord={onOpenRecord} />}
      {tab === 'fields' && <FieldsTab rows={viewRows} winnerIdx={winnerIdx} label={label} />}
      {tab === 'history' && <HistoryTab history={scans.history} error={scans.errors.history} />}
      {tab === 'dependencies' && <DepsTab deps={scans.deps} error={scans.errors.deps} onOpenRecord={onOpenRecord} />}
      {tab === 'typed' && <TypedRecordPanel matrix={matrix} plugin={plugin} onChanged={onRecordChanged} />}
    </>
  );
}
