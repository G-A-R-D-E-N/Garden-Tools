import { Play, Search } from 'lucide-react';
import { isGridActionDisabled, isGridInvalid, onEnterKey, type CellBrowserPaneProps } from './cellBrowserModel';

export default function CellBrowserGridPane({ p }: { p: CellBrowserPaneProps }) {
  const { worldspace, gridX, gridY, busy, unavailable, noEnv } = p;
  const { wsMatches, wsLoading } = p;
  const gridInvalid = isGridInvalid(worldspace, gridX, gridY);
  return (
    <div className="cell-grid-pane">
      <div className="cell-dropdown">
        <div className="cell-dropdown-search">
          <Search size={13} className="cell-search-icon" />
          <input
            value={worldspace}
            onChange={e => p.onWorldspace(e.target.value)}
            placeholder={noEnv ? 'Load a modlist first…' : 'Search worldspaces…'}
            disabled={unavailable || noEnv}
            onKeyDown={onEnterKey(p.onLoadGrid)}
          />
          {wsLoading && <span className="cell-dropdown-spinner" title="Updating…" />}
        </div>
        <div className="cell-dropdown-list cell-dropdown-list-short">
          {noEnv || unavailable ? (
            <div className="cell-suggest-empty">
              {unavailable ? 'Cell bridge unavailable.' : 'Load a modlist to browse worldspaces.'}
            </div>
          ) : wsMatches === null ? (
            <div className="cell-suggest-empty">Loading…</div>
          ) : wsMatches.length === 0 ? (
            <div className="cell-suggest-empty">No matching worldspaces.</div>
          ) : (
            wsMatches.map((h, i) => (
              <div
                key={`${h.FormKey}:${i}`}
                className={`cell-suggest-row${worldspace.trim() === h.FormKey ? ' selected' : ''}`}
                onClick={() => p.onWorldspace(h.FormKey)}
              >
                <span className="cell-suggest-id">{h.EditorID || h.FormKey}</span>
                {h.Name && <span className="cell-suggest-name">"{h.Name}"</span>}
                <span className="cell-suggest-plugin">{h.Plugin}</span>
              </div>
            ))
          )}
        </div>
      </div>
      <div className="cell-grid-inputs">
        <label>
          X
          <input
            type="number"
            value={gridX}
            onChange={e => p.onGridX(e.target.value)}
            disabled={unavailable || noEnv}
            onKeyDown={onEnterKey(p.onLoadGrid)}
          />
        </label>
        <label>
          Y
          <input
            type="number"
            value={gridY}
            onChange={e => p.onGridY(e.target.value)}
            disabled={unavailable || noEnv}
            onKeyDown={onEnterKey(p.onLoadGrid)}
          />
        </label>
      </div>
      <div className="cell-grid-actions">
        <button
          className="papyrus-run cell-load-btn"
          onClick={() => p.onLoadGrid()}
          disabled={isGridActionDisabled(busy, unavailable, noEnv, gridInvalid)}
        >
          <Play size={14} /> {busy ? 'Loading…' : 'Load Cell'}
        </button>
        <button
          className="papyrus-run cell-load-btn"
          onClick={() => p.onCreate()}
          disabled={isGridActionDisabled(busy, unavailable, noEnv, gridInvalid)}
          title="Create a new exterior CELL via CreateRecord with worldspace FormKey, x, and y"
        >
          <Play size={14} /> {busy ? 'Working…' : 'Create exterior CELL'}
        </button>
      </div>
    </div>
  );
}
