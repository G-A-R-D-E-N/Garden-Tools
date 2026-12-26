import { EyeOff, Link2, Clock, Network, Redo2, Search, Undo2 } from 'lucide-react';
import { TYPED_RECORD_TYPES, type ConflictMatrix } from '../../core/backend';
import type { buildActions } from '../../Workspace/actions';
import { ActionsMenu } from './RecordViewWorkspace';
import type { RecordUndo } from './RecordViewModel';
import type { RecordFilters } from './useRecordRows';
import type { RecordTab } from './useRecordViewState';

function TabBtn({ id, current, set, children, count }: {
  id: RecordTab; current: RecordTab; set: (t: RecordTab) => void;
  children: React.ReactNode; count?: number;
}) {
  return (
    <button className={`rv-tab ${current === id ? 'active' : ''}`} onClick={() => set(id)}>
      {children}
      {count !== undefined && count > 0 && <span className="rv-tab-count">{count}</span>}
    </button>
  );
}

function FilterControls({ filters, emptyCount }: { filters: RecordFilters; emptyCount: number }) {
  const { filter, setFilter, grouped, setGrouped, rawView, hideEmpty, setHideEmpty, onlyDiffing, setOnlyDiffing } = filters;
  return (
    <>
      <div className="rv-filter">
        <Search size={12} />
        <input aria-label="Filter fields" value={filter} onChange={e => setFilter(e.target.value)} placeholder="Filter fields..." />
      </div>
      <button className={`rv-toggle-btn ${grouped && !rawView ? 'on' : ''}`} aria-pressed={grouped} disabled={rawView}
        onClick={() => setGrouped(v => !v)} title="Group fields into sections">Grouped</button>
      <button className={`rv-toggle-btn ${hideEmpty && !rawView ? 'on' : ''}`} aria-pressed={hideEmpty} disabled={rawView}
        onClick={() => setHideEmpty(v => !v)} title="Hide rows that are empty, 0 or none in every plugin">
        Hide empty ({emptyCount})
      </button>
      <button className={`rv-toggle-btn ${onlyDiffing ? 'on' : ''}`} aria-pressed={onlyDiffing} onClick={() => setOnlyDiffing(v => !v)}>
        <EyeOff size={12} /> Only conflicts
      </button>
    </>
  );
}

function UndoRedo({ matrix, undo }: { matrix: ConflictMatrix; undo: RecordUndo }) {
  const stackTip = (verb: string, entry: RecordUndo['undoEntry'], empty: string) => {
    if (!entry) return empty;
    const elsewhere = entry.scope && entry.scope.formKey !== matrix.FormKey ? ` (${entry.scope.formKey} in ${entry.scope.plugin})` : '';
    return `${verb}: ${entry.label}${elsewhere}`;
  };
  return (
    <>
      <button className="rv-toggle-btn" aria-label="Undo" disabled={!undo.canUndo}
        title={stackTip('Undo', undo.undoEntry, 'Nothing to undo')} onClick={() => undo.undo()}><Undo2 size={12} /></button>
      <button className="rv-toggle-btn" aria-label="Redo" disabled={!undo.canRedo}
        title={stackTip('Redo', undo.redoEntry, 'Nothing to redo')} onClick={() => undo.redo()}><Redo2 size={12} /></button>
    </>
  );
}

export default function RecordTabBar({ matrix, tab, counts, filters, undo, headerActions }: {
  matrix: ConflictMatrix;
  tab: { current: RecordTab; set: (t: RecordTab) => void };
  counts: { fields: number; conflicts: number; references?: number; empty: number };
  filters: RecordFilters;
  undo: RecordUndo;
  headerActions: ReturnType<typeof buildActions>;
}) {
  const { current, set } = tab;
  return (
    <div className="rv-tab-bar">
      <TabBtn id="grid" current={current} set={set}>Diff View</TabBtn>
      <TabBtn id="fields" current={current} set={set} count={counts.fields}>Fields</TabBtn>
      <TabBtn id="conflicts" current={current} set={set} count={counts.conflicts}>Conflicts</TabBtn>
      <TabBtn id="references" current={current} set={set} count={counts.references}>
        <Link2 size={12} /> References
      </TabBtn>
      <TabBtn id="history" current={current} set={set}><Clock size={12} /> History</TabBtn>
      <TabBtn id="dependencies" current={current} set={set}><Network size={12} /> Deps</TabBtn>
      {TYPED_RECORD_TYPES.includes(matrix.Type) && <TabBtn id="typed" current={current} set={set}>Typed Fields</TabBtn>}
      <span className="rv-bar-spacer" />
      {current === 'grid' && <FilterControls filters={filters} emptyCount={counts.empty} />}
      <UndoRedo matrix={matrix} undo={undo} />
      <ActionsMenu actions={headerActions} />
    </div>
  );
}
