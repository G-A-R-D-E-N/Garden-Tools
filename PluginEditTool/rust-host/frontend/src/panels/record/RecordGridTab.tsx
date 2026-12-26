import { useState, type RefObject } from 'react';
import { HelpCircle } from 'lucide-react';
import { DestructiblePanel, RecordFlagsPanel, RecordModelPreview } from './RecordViewPanels';
import { RecordGrid, type GridCtx, type GridItem } from './RecordViewWorkspace';
import { LEVEL_BADGES, LEGEND_CELLS, LEGEND_ROWS, type SeverityFilter } from './RecordViewModel';
import type { RecordFilters } from './useRecordRows';
import { useStoredChoice } from './useRecordViewState';

const DESTRUCTIBLE_RECORD_TYPES = new Set([
  'ACTI', 'ALCH', 'AMMO', 'ARMO', 'BOOK', 'CONT', 'DOOR', 'FURN',
  'INGR', 'KEYM', 'LIGH', 'LVLI', 'MISC', 'MSTT', 'NPC_', 'PROJ',
  'STAT', 'TACT', 'TERM', 'WEAP',
]);

type ColumnWidthMode = 'standard' | 'fitAll' | 'fitText' | 'fitSmart';

function Legend() {
  return (
    <div className="rv-legend">
      <h4>Row: record state</h4>
      {LEGEND_ROWS.map(l => (
        <div key={l.cls} className="rv-legend-row">
          <span className={`rv-legend-swatch ${l.cls}`} />
          <span>{l.label}</span>
        </div>
      ))}
      <h4>Value: per plugin</h4>
      {LEGEND_CELLS.map(l => (
        <div key={l.cls} className="rv-legend-row">
          <span className="rv-legend-swatch" />
          <span className={l.cls}>{l.label}</span>
        </div>
      ))}
    </div>
  );
}

function GridToolbar({ level, plugin, filters, width, legend }: {
  level: GridCtx['matrix']['Level'];
  plugin: string;
  filters: RecordFilters;
  width: { mode: ColumnWidthMode; set: (m: ColumnWidthMode) => void };
  legend: { open: boolean; toggle: () => void };
}) {
  const { rawView, setRawView, valueFilter, setValueFilter, severityFilter, setSeverityFilter } = filters;
  const badge = LEVEL_BADGES[level];
  return (
    <div className="rv-toolbar">
      <button className={`rv-toggle-btn ${rawView ? 'on' : ''}`} aria-pressed={rawView} onClick={() => setRawView(v => !v)}>
        Raw / Advanced
      </button>
      <span className="rv-tb-label">by value</span>
      <div className="rv-filter">
        <input value={valueFilter} onChange={e => setValueFilter(e.target.value)} placeholder="any value…" />
      </div>
      <select className="rv-status-filter" value={severityFilter}
        onChange={e => setSeverityFilter(e.target.value as SeverityFilter)} title="Filter rows by conflict severity">
        <option value="all">All rows</option>
        <option value="override">Conflicts (override+)</option>
        <option value="conflict">Real conflicts (conflict+)</option>
        <option value="critical">Critical only</option>
      </select>
      <select className="rv-status-filter" value={width.mode}
        onChange={e => width.set(e.target.value as ColumnWidthMode)} title="How plugin columns share the available width">
        <option value="standard">Column width: Standard</option>
        <option value="fitAll">Column width: Fit All</option>
        <option value="fitText">Column width: Fit Text</option>
        <option value="fitSmart">Column width: Fit Smart</option>
      </select>
      {badge && <span className={`rv-lvl-badge ${badge.cls}`}>{badge.label}</span>}
      <span className="rv-tb-src" title={`Opened from ${plugin}`}>{plugin}</span>
      <button className="rv-legend-btn" onClick={legend.toggle} title="What the colours mean">
        <HelpCircle size={12} /> Legend
      </button>
      {legend.open && <Legend />}
    </div>
  );
}

export default function RecordGridTab({ active, ctx, plugin, filters, items, expandable, editablePlugins, gridRef, onRecordChanged, onReload }: {
  active: boolean;
  ctx: GridCtx;
  plugin: string;
  filters: RecordFilters;
  items: GridItem[];
  expandable: boolean;
  editablePlugins: string[];
  gridRef: RefObject<HTMLDivElement | null>;
  onRecordChanged: () => Promise<void>;
  onReload: () => Promise<void>;
}) {
  const [legendOpen, setLegendOpen] = useState(false);
  const [destOpen, setDestOpen] = useState(false);
  const [flagsOpen, setFlagsOpen] = useState(false);
  const [columnWidthMode, changeColumnWidthMode] = useStoredChoice<ColumnWidthMode>('rvColumnWidthMode', 'fitAll');
  const { matrix, winnerIdx } = ctx;
  if (!active) return null;
  return (
    <>
      <GridToolbar level={matrix.Level} plugin={plugin} filters={filters}
        width={{ mode: columnWidthMode, set: changeColumnWidthMode }}
        legend={{ open: legendOpen, toggle: () => setLegendOpen(o => !o) }} />
      <div className="rv-grid-scroll" ref={gridRef}>
        <RecordModelPreview matrix={matrix} col={winnerIdx} />
        <RecordGrid ctx={ctx} items={items} widthMode={columnWidthMode} expandable={expandable}
          onToggleSection={(id, open) => filters.setSectionOpen(prev => ({ ...prev, [id]: open }))} />
        <details className="rv-dest-section" onToggle={e => setFlagsOpen(e.currentTarget.open)}>
          <summary className="rv-dest-summary">Record Header Flags</summary>
          {flagsOpen && (
            <RecordFlagsPanel
              key={`${matrix.FormKey}|${plugin}`}
              formKey={matrix.FormKey}
              plugins={matrix.Plugins}
              initialPlugin={plugin}
              editablePlugins={editablePlugins}
              onChanged={onRecordChanged}
            />
          )}
        </details>
        {DESTRUCTIBLE_RECORD_TYPES.has(matrix.Type) && (
          <details className="rv-dest-section" onToggle={e => setDestOpen(e.currentTarget.open)}>
            <summary className="rv-dest-summary">Destruction Stages (DEST)</summary>
            {destOpen && (
              <DestructiblePanel
                embedded
                pluginName={plugin}
                initialFormId={matrix.FormKey}
                onChanged={() => { void onReload(); }}
              />
            )}
          </details>
        )}
      </div>
    </>
  );
}
