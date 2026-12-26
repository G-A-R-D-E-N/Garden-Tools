import { AlertCircle, FileBox, Filter, Search, X } from 'lucide-react';
import type { AppInterop, ConflictEntry, SearchHit } from '../core/backend';
import { errorMessage } from '../core/errors';
import ExplorerTree, { type RecordNode } from './ExplorerTree';
import FavouritesList from './FavouritesList';
import RecordFilterPanel from './RecordFilterPanel';
import type { RecordFilter } from './recordFilter';
import SelectedRefFlagActions from '../panels/record/SelectedRefFlagActions';
import ConflictsPanel from './ConflictsPanel';
import type { PatchKind } from './useConflictBatch';
import { modeOf, type ConflictSelection, type SelectMode } from './conflictSelection';
import type { Favourite } from './favourites';
import type { RecordUndo } from '../panels/record/recordUndo';
import type { OpenRecordItem } from './recordsWorkspaceTypes';

const hitKey = (h: SearchHit) => `${h.FormKey}|${h.Plugin}`;

export interface RecordsBrowserProps {
  browserWidth: number;
  treeMode: 'files' | 'conflicts';
  plugins: RecordNode[];
  backend: AppInterop | null;
  search: string;
  onChangeSearch: (value: string) => void;
  searchRegex: boolean;
  onToggleSearchRegex: () => void;
  searchResults: SearchHit[] | null;
  errorStr: string;
  onClearError: () => void;
  onSetError: (value: string) => void;
  exportStatus: string;
  exportSelected: () => void;
  favourites: Favourite[];
  favouritesOpen: boolean;
  onToggleFavourites: () => void;
  onOpenByFormKey: (formKey: string, plugin: string) => Promise<void>;
  onRemoveFavourite: (key: string) => void;
  filterOpen: boolean;
  launchFilter: RecordFilter | null;
  onToggleFilter: () => void;
  onCloseFilter: () => void;
  recSel: ConflictSelection;
  recPicked: SearchHit[];
  recHidden: number;
  recDupes: boolean;
  recComparing: boolean;
  conflictBusy: boolean;
  onSelectHit: (hit: SearchHit, mode: SelectMode) => void;
  onClearRecSel: () => void;
  onCopyRecs: () => void;
  onCompareRecs: (items: Array<{ formKey: string; plugin: string }>) => Promise<void>;
  onOpenRecordInView: (path: string, node: RecordNode) => void;
  onOpenHit: (hit: SearchHit) => Promise<void>;
  onHeaderPluginChange: (plugin: string | null) => void;
  deleteTreeRecord: (path: string, node: RecordNode) => Promise<void>;
  onPluginContextMenu: (plugin: string, x: number, y: number) => void;
  recordUndo: RecordUndo;
  openRecord: OpenRecordItem | null;
  onReloadMatrix: () => Promise<void>;
  conflicts: ConflictEntry[] | null;
  conflictSel: ConflictSelection;
  onRescanConflicts: () => void;
  onBatchCopyConflicts: () => void;
  onBuildConflictPatch: (kind: PatchKind) => void;
  onSelectConflict: (formKey: string, mode: SelectMode) => void;
  onClearConflictSel: () => void;
}

export default function RecordsBrowser(props: RecordsBrowserProps) {
  const {
    browserWidth, treeMode, plugins, errorStr, onClearError, exportStatus, favourites, favouritesOpen,
    onToggleFavourites, onOpenByFormKey, onRemoveFavourite, filterOpen, launchFilter, onCloseFilter,
    onOpenHit, conflicts, conflictSel, conflictBusy, onRescanConflicts, onBatchCopyConflicts,
    onBuildConflictPatch, onSelectConflict, onClearConflictSel,
  } = props;
  return (
    <div className="records-browser" style={{ width: browserWidth }}>
      {treeMode === 'files' && <RecordsSearchBar {...props} />}

      {errorStr && (
        <div className="records-error">
          <AlertCircle size={13} />
          <span className="records-error-text">{errorStr}</span>
          <button type="button" className="records-error-clear" onClick={onClearError} title="Dismiss">
            <X size={12} />
          </button>
        </div>
      )}

      {exportStatus && <div className="records-export-status" role="status">{exportStatus}</div>}

      {treeMode === 'files' && favourites.length > 0 && (
        <FavouritesList
          favourites={favourites}
          open={favouritesOpen}
          onToggle={onToggleFavourites}
          onOpen={onOpenByFormKey}
          onRemove={onRemoveFavourite}
        />
      )}

      {treeMode === 'files' && filterOpen && (
        <RecordFilterPanel
          initial={launchFilter}
          plugins={plugins.map(p => p.Key)}
          onOpenHit={onOpenHit}
          onClose={onCloseFilter}
        />
      )}

      {treeMode === 'files' && !filterOpen && <RecordsTree {...props} />}

      {treeMode === 'conflicts' && (
        <ConflictsPanel
          conflicts={conflicts}
          conflictSel={conflictSel}
          conflictBusy={conflictBusy}
          onRescan={onRescanConflicts}
          onBatchCopy={onBatchCopyConflicts}
          onBuildPatch={onBuildConflictPatch}
          onSelect={onSelectConflict}
          onClear={onClearConflictSel}
          onOpen={onOpenByFormKey}
        />
      )}
    </div>
  );
}

function RecordsSearchBar({ search, onChangeSearch, searchRegex, onToggleSearchRegex, filterOpen, onToggleFilter }: RecordsBrowserProps) {
  return (
    <div className="records-search" data-tour="records-search">
      <Search size={13} />
      <input
        value={search}
        onChange={e => onChangeSearch(e.target.value)}
        placeholder="Search plugins & records…"
      />
      <button
        type="button"
        className={`records-search-regex ${searchRegex ? 'active' : ''}`}
        onClick={onToggleSearchRegex}
        title="Regex search"
        aria-label="Regex search"
        aria-pressed={searchRegex}
      >
        .*
      </button>
      <button
        type="button"
        className={`records-search-regex ${filterOpen ? 'active' : ''}`}
        onClick={onToggleFilter}
        title="Filter records by signature, plugin, conflict and cleaning candidates"
        aria-label="Record filter"
        aria-pressed={filterOpen}
      >
        <Filter size={12} />
      </button>
      {search && (
        <button
          type="button"
          className="records-search-clear"
          onClick={() => onChangeSearch('')}
          title="Clear"
        >
          <X size={13} />
        </button>
      )}
    </div>
  );
}

function RecordsTree(props: RecordsBrowserProps) {
  const {
    plugins, errorStr, search, backend, onHeaderPluginChange, onOpenRecordInView, deleteTreeRecord,
    onPluginContextMenu, recPicked, onClearRecSel,
  } = props;
  return (
    <div className="records-tree">
      {plugins.length === 0 && !errorStr ? (
        <div className="sidebar-empty">
          No plugins loaded. Click &quot;Load Game / Mods&quot; above to pick your game or MO2 folder.
        </div>
      ) : (
        <>
          {plugins
            .filter(p => !search.trim() || p.Key.toLowerCase().includes(search.trim().toLowerCase()))
            .map((p, i) => (
              <ExplorerTree
                key={`${p.Key}:${i}`}
                path={p.Key}
                node={p}
                backend={backend}
                onOpenRecord={(path, node) => { onHeaderPluginChange(null); onOpenRecordInView(path, node); }}
                onOpenFileHeader={pluginName => onHeaderPluginChange(pluginName)}
                onDeleteRecord={deleteTreeRecord}
                tabStop={i === 0}
                onPluginContextMenu={onPluginContextMenu}
              />
            ))}

          {(search.trim().length >= 2 || recPicked.length > 0) && (
            <div
              className="records-results"
              aria-label="Records"
              tabIndex={0}
              onKeyDown={e => { if (e.key === 'Escape') onClearRecSel(); }}
            >
              {recPicked.length > 0 && <SearchSelectionActions {...props} />}
              {search.trim().length >= 2 && <SearchHitList {...props} />}
            </div>
          )}
        </>
      )}
    </div>
  );
}

function SearchSelectionActions({
  conflictBusy, recDupes, recComparing, recPicked, recHidden, onCopyRecs, onCompareRecs, onSetError,
  exportStatus, exportSelected, recordUndo, openRecord, onReloadMatrix, onClearRecSel,
}: RecordsBrowserProps) {
  return (
    <div className="conflicts-actions">
      <button
        type="button"
        className="sidebar-action-btn"
        disabled={conflictBusy || recDupes}
        title={recDupes ? 'A patch can hold only one version of a record; untick one of the duplicates' : undefined}
        onClick={onCopyRecs}
      >
        Copy selected as override…
      </button>
      <button
        type="button"
        className="sidebar-action-btn"
        disabled={conflictBusy || recComparing || recDupes || recPicked.length < 2}
        title={recDupes
          ? 'Both selections are the same record; open it to see every plugin\'s version'
          : recPicked.length >= 2
            ? 'Show the selected records side by side'
            : 'Select at least two records to compare'}
        onClick={() => onCompareRecs(recPicked.map(h => ({ formKey: h.FormKey, plugin: h.Plugin })))
          .catch(err => onSetError(errorMessage(err) ?? JSON.stringify(err)))}
      >
        Compare selected
      </button>
      <button
        type="button"
        className="sidebar-action-btn"
        disabled={!!exportStatus}
        title="Save every field of the selected records to a JSON file"
        onClick={exportSelected}
      >
        Export selected…
      </button>
      <SelectedRefFlagActions
        picked={recPicked}
        disabled={conflictBusy}
        onChanged={async formKeys => {
          formKeys.forEach(key => recordUndo.dropRecord(key));
          if (openRecord) await onReloadMatrix();
        }}
      />
      <button type="button" className="sidebar-action-btn" onClick={onClearRecSel}>Clear</button>
      <span className="conflicts-selected">{`${recPicked.length} selected (${recHidden} hidden)`}</span>
    </div>
  );
}

function SearchHitList({ searchResults, recSel, onSelectHit, onOpenHit }: RecordsBrowserProps) {
  return (
    <>
      <div className="records-results-head">
        RECORDS {searchResults === null ? '…' : `(${searchResults.length})`}
      </div>
      {searchResults === null ? (
        <div className="sidebar-empty">Searching…</div>
      ) : searchResults.length === 0 ? (
        <div className="sidebar-empty">No matching records.</div>
      ) : (
        searchResults.map((h, i) => (
          <div
            key={`${h.Plugin}:${h.FormKey}:${i}`}
            className={`records-result${recSel[hitKey(h)] ? ' selected' : ''}`}
            onClick={e => {
              const mode = modeOf(e);
              onSelectHit(h, mode);
              if (mode === 'plain') void onOpenHit(h);
            }}
            title={`${h.FormKey} · ${h.Plugin}`}
          >
            <input
              type="checkbox"
              aria-label={h.EditorID || h.FormKey}
              checked={!!recSel[hitKey(h)]}
              onClick={e => e.stopPropagation()}
              onChange={() => onSelectHit(h, 'toggle')}
            />
            <FileBox size={13} color="#569CD6" />
            <span className="sr-id">{h.EditorID || h.FormKey}</span>
            <span className="sr-type">{h.Type}</span>
          </div>
        ))
      )}
    </>
  );
}
