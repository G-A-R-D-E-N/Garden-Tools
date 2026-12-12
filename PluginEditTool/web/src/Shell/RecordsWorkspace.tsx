import { useCallback, useState, type MouseEvent as ReactMouseEvent } from 'react';
import {
  AlertCircle, ChevronDown, Database, FileBox, Files, Filter, GitCompare, PanelLeftClose, PanelLeftOpen, Search, X, Zap,
} from 'lucide-react';
import { getBackend, getMasters, type AppInterop, type ConflictEntry, type ConflictMatrix, type SearchHit } from '../core/backend';
import type { RecordTab } from '../panels/record/RecordView';
import RecordView from '../panels/record/RecordView';
import MastersPanel from '../panels/plugin/MastersPanel';
import SpreadsheetPanel from '../panels/record/SpreadsheetPanel';
import { useRecordUndo } from '../panels/record/recordUndo';
import SelectedRefFlagActions from '../panels/record/SelectedRefFlagActions';
import { errorMessage } from '../core/errors';
import { exportPluginRecords, exportSelectedRecords, saveRecordExport, type RecordExportDoc } from '../panels/record/recordExport';
import ExplorerTree, { type RecordNode } from './ExplorerTree';
import { useTreeRecordDelete } from './useTreeRecordDelete';
import ConflictsPanel from './ConflictsPanel';
import PluginContextMenu, { FileMenu, type PluginMenuTarget } from './PluginContextMenu';
import RecordFilterPanel from './RecordFilterPanel';
import type { RecordFilter } from './recordFilter';
import FavouritesList from './FavouritesList';
import CompareView from './CompareView';
import type { CompareView as CompareViewData, PatchKind } from './useConflictBatch';
import { modeOf, type ConflictSelection, type SelectMode } from './conflictSelection';
import type { Favourite } from './favourites';
import './RecordsWorkspace.css';

export interface OpenRecordItem {
  title: string;
  plugin: string;
  matrix: ConflictMatrix;
}

export interface McpLiveMsg {
  Tool: string;
  Plugin: string;
  Record: string;
  Field: string;
  Summary: string;
  IsWrite: boolean;
  ts: number;
  isNew?: boolean;
}

export interface RecordsWorkspaceProps {
  treeMode: 'files' | 'conflicts';
  onChangeTreeMode: (mode: 'files' | 'conflicts') => void;
  startupFilter?: RecordFilter | null;
  plugins: RecordNode[];
  backend: AppInterop | null;
  onOpenLoadGame: () => void;
  onScanConflicts: () => void;
  onScanBrokenRefs: () => void;
  brokenRefsScanning: boolean;
  onRefresh: () => void;
  search: string;
  onChangeSearch: (value: string) => void;
  searchRegex: boolean;
  onToggleSearchRegex: () => void;
  searchResults: SearchHit[] | null;
  errorStr: string;
  onClearError: () => void;
  onSetError: (value: string) => void;
  favourites: Favourite[];
  favouritesOpen: boolean;
  onToggleFavourites: () => void;
  onRemoveFavourite: (key: string) => void;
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
  onOpenByFormKey: (formKey: string, plugin: string) => Promise<void>;
  conflicts: ConflictEntry[] | null;
  conflictSel: ConflictSelection;
  onRescanConflicts: () => void;
  onBatchCopyConflicts: () => void;
  onBuildConflictPatch: (kind: PatchKind) => void;
  onSelectConflict: (formKey: string, mode: SelectMode) => void;
  onClearConflictSel: () => void;
  openRecords: OpenRecordItem[];
  activeKey: string;
  openRecord: OpenRecordItem | null;
  recordLoading: boolean;
  recordTab: RecordTab;
  onSelectRecordTab: (formKey: string) => void;
  onCloseRecordTab: (formKey: string) => void;
  onRecordTabChange: (tab: RecordTab) => void;
  onReloadMatrix: () => Promise<void>;
  aiHighlightField: string;
  aiHighlightSeq: number;
  onPluginsChanged: () => void;
  compareView: CompareViewData | null;
  onCloseCompareView: () => void;
  mcpFeed: McpLiveMsg[];
  mcpActive: boolean;
  onClearMcpFeed: () => void;
  undoSession?: string;
  onSetStatus?: (value: string) => void;
}

const hitKey = (h: SearchHit) => `${h.FormKey}|${h.Plugin}`;

export default function RecordsWorkspace({
  treeMode, onChangeTreeMode, startupFilter = null, plugins, backend,
  onOpenLoadGame, onScanConflicts, onScanBrokenRefs, brokenRefsScanning, onRefresh,
  search, onChangeSearch, searchRegex, onToggleSearchRegex, searchResults,
  errorStr, onClearError, onSetError,
  favourites, favouritesOpen, onToggleFavourites, onRemoveFavourite,
  recSel, recPicked, recHidden, recDupes, recComparing, conflictBusy,
  onSelectHit, onClearRecSel, onCopyRecs, onCompareRecs,
  onOpenRecordInView, onOpenHit, onOpenByFormKey,
  conflicts, conflictSel, onRescanConflicts, onBatchCopyConflicts, onBuildConflictPatch, onSelectConflict, onClearConflictSel,
  openRecords, activeKey, openRecord, recordLoading, recordTab,
  onSelectRecordTab, onCloseRecordTab, onRecordTabChange, onReloadMatrix,
  aiHighlightField, aiHighlightSeq, onPluginsChanged,
  compareView, onCloseCompareView,
  mcpFeed, mcpActive, onClearMcpFeed, undoSession = '', onSetStatus,
}: RecordsWorkspaceProps) {
  const recordUndo = useRecordUndo(`${undoSession}|${plugins.map(p => p.Key).join('|')}`, (formKey, pluginName) =>
    formKey === openRecord?.matrix.FormKey ? onReloadMatrix() : onOpenByFormKey(formKey, pluginName));
  const deleteTreeRecord = useTreeRecordDelete(onSetError, formKey => {
    recordUndo.dropRecord(formKey);
    if (formKey === openRecord?.matrix.FormKey) void onReloadMatrix();
    else onCloseRecordTab(formKey);
    onPluginsChanged();
  });
  const [browserOpen, setBrowserOpen] = useState(true);
  const [exportStatus, setExportStatus] = useState('');
  const [pluginMenu, setPluginMenu] = useState<PluginMenuTarget | null>(null);
  const [fileMenu, setFileMenu] = useState<{ x: number; y: number } | null>(null);
  const closePluginMenu = useCallback(() => setPluginMenu(null), []);
  const closeFileMenu = useCallback(() => setFileMenu(null), []);
  const reportStatus = (text: string) => { if (text.includes('\n')) onSetError(text); else onSetStatus?.(text); };
  const reloadAfterPluginAction = async () => { if (openRecord) await onReloadMatrix(); };

  const runExport = async (fileName: string, read: (onProgress: (done: number, total: number) => void) => Promise<RecordExportDoc>) => {
    if (exportStatus) return;
    setExportStatus(`Exporting ${fileName}…`);
    try {
      const doc = await read((done, total) => setExportStatus(`Exporting ${fileName}: ${done} of ${total} records`));
      saveRecordExport(fileName, doc);
    } catch (err) {
      onSetError(`Could not export ${fileName}: ${errorMessage(err) ?? String(err)}`);
    } finally {
      setExportStatus('');
    }
  };
  const exportPlugin = (plugin: string) => {
    const backend = getBackend();
    if (!backend) { onSetError('Export needs the desktop app: the plugin backend is not available.'); return; }
    void runExport(`${plugin}.records.json`, p => exportPluginRecords(backend, getMasters(), plugin, p));
  };
  const exportSelected = () => {
    const backend = getBackend();
    if (!backend) { onSetError('Export needs the desktop app: the plugin backend is not available.'); return; }
    const plugins = new Set(recPicked.map(h => h.Plugin));
    const name = plugins.size === 1 ? `${[...plugins][0]} - selected records.json` : 'selected records.json';
    void runExport(name, p => exportSelectedRecords(backend,
      recPicked.map(h => ({ plugin: h.Plugin, formKey: h.FormKey, editorId: h.EditorID, type: h.Type })), p));
  };
  const [browserWidth, setBrowserWidth] = useState(() => Number(localStorage.getItem('recordsBrowserWidth') || 290));
  const [headerPlugin, setHeaderPlugin] = useState<string | null>(null);
  const [seenLoading, setSeenLoading] = useState(recordLoading);
  if (recordLoading !== seenLoading) {
    setSeenLoading(recordLoading);
    if (recordLoading) setHeaderPlugin(null);
  }
  const [showBulkTable, setShowBulkTable] = useState(false);
  const [filterOpen, setFilterOpen] = useState(startupFilter !== null);
  const [launchFilter, setLaunchFilter] = useState<RecordFilter | null>(startupFilter);
  if (launchFilter && treeMode !== 'files') setLaunchFilter(null);
  const closeFilter = () => { setFilterOpen(false); setLaunchFilter(null); };

  const onBrowserResizeStart = useCallback((e: ReactMouseEvent) => {
    e.preventDefault();
    const startX = e.clientX;
    const startW = browserWidth;
    const onMove = (mv: MouseEvent) => {
      const w = Math.max(220, Math.min(620, startW + (mv.clientX - startX)));
      setBrowserWidth(w);
      localStorage.setItem('recordsBrowserWidth', String(w));
    };
    const onUp = () => {
      document.removeEventListener('mousemove', onMove);
      document.removeEventListener('mouseup', onUp);
      document.body.style.cursor = '';
      document.body.style.userSelect = '';
    };
    document.addEventListener('mousemove', onMove);
    document.addEventListener('mouseup', onUp);
    document.body.style.cursor = 'col-resize';
    document.body.style.userSelect = 'none';
  }, [browserWidth]);

  return (
    <div className="records-workspace">
      <div className="records-actionbar">
        <button
          type="button"
          className="records-toggle-btn"
          onClick={() => setBrowserOpen(v => !v)}
          title={browserOpen ? 'Collapse record browser for full-width editor' : 'Show record browser'}
          aria-label={browserOpen ? 'Collapse record browser' : 'Show record browser'}
        >
          {browserOpen ? <PanelLeftClose size={14} /> : <PanelLeftOpen size={14} />}
          <span>{browserOpen ? 'Hide Browser' : 'Show Browser'}</span>
        </button>

        <button
          type="button"
          className="records-toggle-btn"
          aria-haspopup="menu"
          aria-expanded={!!fileMenu}
          title="New plugin, load additional plugin"
          onClick={e => {
            e.stopPropagation();
            const box = e.currentTarget.getBoundingClientRect();
            setFileMenu(fileMenu ? null : { x: box.left, y: box.bottom + 2 });
          }}
        >
          <span>File</span><ChevronDown size={12} />
        </button>

        <div className="tree-mode" data-tour="tree-mode">
          <button
            type="button"
            className={treeMode === 'files' ? 'on' : ''}
            onClick={() => onChangeTreeMode('files')}
            title="The load order, plugin by plugin"
          >
            <Files size={12} /> Files
          </button>
          <button
            type="button"
            className={treeMode === 'conflicts' ? 'on' : ''}
            onClick={() => onChangeTreeMode('conflicts')}
            title="Records more than one plugin touches"
          >
            <GitCompare size={12} /> Conflicts
          </button>
        </div>

        <div className="records-actions" data-tour="records-actions">
          <button type="button" className="sidebar-action-btn" onClick={onOpenLoadGame}>Load Game / Mods</button>
          <button type="button" className="sidebar-action-btn" onClick={onScanConflicts}>Scan Conflicts</button>
          <button
            type="button"
            className="sidebar-action-btn sidebar-action-btn--warn"
            onClick={onScanBrokenRefs}
            disabled={brokenRefsScanning}
            title="Scan all plugins for dangling FormLinks (crash risks)"
          >
            {brokenRefsScanning ? 'Scanning...' : 'Scan Crash Risks'}
          </button>
          <button type="button" className="sidebar-action-btn" onClick={() => setShowBulkTable(true)} title="Bulk-edit records of one type in a table">
            Bulk Table
          </button>
          <button type="button" className="sidebar-action-btn" onClick={onRefresh}>Refresh</button>
        </div>
      </div>

      <div className="records-body">
        {browserOpen && (
          <>
            <div className="records-browser" style={{ width: browserWidth }}>
              {treeMode === 'files' && (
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
                    onClick={() => { if (filterOpen) closeFilter(); else setFilterOpen(true); }}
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
              )}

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
                  onClose={closeFilter}
                />
              )}

              {treeMode === 'files' && !filterOpen && (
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
                            onOpenRecord={(path, node) => { setHeaderPlugin(null); onOpenRecordInView(path, node); }}
                            onOpenFileHeader={pluginName => setHeaderPlugin(pluginName)}
                            onDeleteRecord={deleteTreeRecord}
                            tabStop={i === 0}
                            onPluginContextMenu={(plugin, x, y) => setPluginMenu({ plugin, x, y })}
                          />
                        ))}

                      {(search.trim().length >= 2 || recPicked.length > 0) && (
                        <div
                          className="records-results"
                          aria-label="Records"
                          tabIndex={0}
                          onKeyDown={e => { if (e.key === 'Escape') onClearRecSel(); }}
                        >
                          {recPicked.length > 0 && (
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
                          )}
                          {search.trim().length >= 2 && (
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
                          )}
                        </div>
                      )}
                    </>
                  )}
                </div>
              )}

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
            <div className="records-resizer" onMouseDown={onBrowserResizeStart} />
          </>
        )}

        <div className="records-editor">
          <div className="editor-tabs">
            {headerPlugin && (
              <div className="editor-tab active" title={`${headerPlugin} File Header (Masters & ESL)`}>
                <FileBox size={14} color="#4ec9b0" />
                <span className="editor-tab-label">{headerPlugin} · File Header</span>
                <button
                  type="button"
                  className="tab-close"
                  title="Close"
                  onClick={e => { e.stopPropagation(); setHeaderPlugin(null); }}
                >
                  <X size={14} />
                </button>
              </div>
            )}
            {openRecords.length === 0 && !headerPlugin ? (
              <div className="editor-tab active">
                <Zap size={14} color="#F44747" /> Welcome
              </div>
            ) : openRecords.map(r => (
              <div
                key={r.matrix.FormKey}
                className={`editor-tab ${!headerPlugin && r.matrix.FormKey === activeKey ? 'active' : ''}`}
                onClick={() => { setHeaderPlugin(null); onSelectRecordTab(r.matrix.FormKey); }}
                title={`${r.matrix.FormKey} - ${r.plugin}`}
              >
                <Database size={14} color="#569CD6" />
                <span className="editor-tab-label">{r.title}</span>
                <button
                  type="button"
                  className="tab-close"
                  title="Close"
                  onClick={e => { e.stopPropagation(); onCloseRecordTab(r.matrix.FormKey); }}
                >
                  <X size={14} />
                </button>
              </div>
            ))}
          </div>

          <div className={`editor-content ${(openRecord || headerPlugin) && !recordLoading ? 'has-record' : ''}`}>
            {compareView && <CompareView view={compareView} onClose={onCloseCompareView} />}
            {headerPlugin ? (
              <MastersPanel
                embedded
                initialPlugin={headerPlugin}
                onClose={() => setHeaderPlugin(null)}
              />
            ) : recordLoading ? (
              <div className="welcome-screen glass-panel">
                <Database size={48} color="var(--border-color)" />
                <p>Loading record...</p>
              </div>
            ) : openRecord ? (
              <RecordView
                matrix={openRecord.matrix}
                plugin={openRecord.plugin}
                onReload={onReloadMatrix}
                onOpenRecord={onOpenByFormKey}
                activeTab={recordTab}
                onTabChange={onRecordTabChange}
                highlightField={aiHighlightField}
                highlightSeq={aiHighlightSeq}
                onPluginsChanged={onPluginsChanged}
                selectedRecords={recPicked.map(h => ({ plugin: h.Plugin, formKey: h.FormKey }))}
                selectedTypes={recPicked.map(h => h.Type)}
                setErrorStr={onSetError}
                recordUndo={recordUndo}
              />
            ) : (
              <div className="welcome-screen glass-panel">
                <Database size={64} color="var(--border-color)" />
                <h1>No record open</h1>
                <p>Pick a record from the Records browser or search with Ctrl K.</p>
              </div>
            )}
          </div>

          {mcpFeed.length > 0 && (
            <div className="mcp-feed">
              <div className="mcp-feed-header">
                <span className={`mcp-dot ${mcpActive ? 'mcp-dot-active' : ''}`} />
                <span>MCP TOOL CALLS</span>
                <button type="button" className="mcp-feed-clear" onClick={onClearMcpFeed}>✕</button>
              </div>
              <div className="mcp-feed-rows">
                {mcpFeed.map((ev, i) => (
                  <div key={i} className={`mcp-row ${ev.IsWrite ? 'mcp-row-write' : 'mcp-row-read'} ${i === 0 ? 'mcp-row-new' : ''}`}>
                    <span className="mcp-badge">{ev.Tool}</span>
                    <span className="mcp-summary">{ev.Summary}</span>
                    <span className="mcp-time">{new Date(ev.ts).toLocaleTimeString()}</span>
                  </div>
                ))}
              </div>
            </div>
          )}
        </div>
      </div>

      {fileMenu && (
        <FileMenu x={fileMenu.x} y={fileMenu.y} onClose={closeFileMenu} setStatus={reportStatus} onPluginsChanged={onPluginsChanged} />
      )}
      {pluginMenu && (
        <PluginContextMenu
          menu={pluginMenu}
          onClose={closePluginMenu}
          setStatus={reportStatus}
          onReload={async () => { await reloadAfterPluginAction(); onPluginsChanged(); }}
          onPluginsChanged={onPluginsChanged}
          onPluginClosed={plugin => openRecords
            .filter(r => r.plugin.toLowerCase() === plugin.toLowerCase())
            .forEach(r => onCloseRecordTab(r.matrix.FormKey))}
          onExport={exportPlugin}
        />
      )}

      {showBulkTable && (
        <SpreadsheetPanel
          initialPlugin={openRecord?.plugin}
          onClose={() => setShowBulkTable(false)}
        />
      )}
    </div>
  );
}
