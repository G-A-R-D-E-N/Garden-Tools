import { useCallback, useState, type MouseEvent as ReactMouseEvent } from 'react';
import { ChevronDown, Files, GitCompare, PanelLeftClose, PanelLeftOpen } from 'lucide-react';
import type { AppInterop, ConflictEntry, SearchHit } from '../core/backend';
import RecordsEditorPane, { type RecordTab } from './RecordsEditorPane';
import RecordsBrowser from './RecordsBrowser';
import SpreadsheetPanel from '../panels/record/SpreadsheetPanel';
import { useRecordUndo } from '../panels/record/recordUndo';
import { useTreeRecordDelete } from './useTreeRecordDelete';
import PluginContextMenu, { FileMenu, type PluginMenuTarget } from './PluginContextMenu';
import type { RecordFilter } from './recordFilter';
import type { CompareView as CompareViewData, PatchKind } from './useConflictBatch';
import type { ConflictSelection, SelectMode } from './conflictSelection';
import type { Favourite } from './favourites';
import type { RecordNode } from './ExplorerTree';
import { recordTabId, type McpLiveMsg, type OpenRecordItem } from './recordsWorkspaceTypes';
import { useRecordsExport } from './useRecordsExport';
import './RecordsWorkspace.css';

export type { McpLiveMsg, OpenRecordItem } from './recordsWorkspaceTypes';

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
  onRefreshMatrices: (formKeys: readonly string[]) => Promise<void>;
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

type FileMenuAt = { x: number; y: number } | null;

function useBrowserWidth() {
  const [browserWidth, setBrowserWidth] = useState(() => Number(localStorage.getItem('recordsBrowserWidth') || 290));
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

  return { browserWidth, onBrowserResizeStart };
}

function useLaunchFilter(startupFilter: RecordFilter | null, treeMode: 'files' | 'conflicts') {
  const [filterOpen, setFilterOpen] = useState(startupFilter !== null);
  const [launchFilter, setLaunchFilter] = useState<RecordFilter | null>(startupFilter);
  if (launchFilter && treeMode !== 'files') setLaunchFilter(null);
  const closeFilter = () => { setFilterOpen(false); setLaunchFilter(null); };
  const toggleFilter = () => { if (filterOpen) closeFilter(); else setFilterOpen(true); };

  return { filterOpen, launchFilter, closeFilter, toggleFilter };
}

export default function RecordsWorkspace(props: RecordsWorkspaceProps) {
  const {
    treeMode, startupFilter = null, plugins, onSetError, recPicked, onOpenByFormKey, openRecords, openRecord,
    recordLoading, onCloseRecordTab, onReloadMatrix, onRefreshMatrices, onPluginsChanged, undoSession = '', onSetStatus,
  } = props;
  const recordUndo = useRecordUndo(`${undoSession}|${plugins.map(p => p.Key).join('|')}`, (formKey, pluginName) =>
    formKey === openRecord?.matrix.FormKey ? onReloadMatrix() : onOpenByFormKey(formKey, pluginName));
  const deleteTreeRecord = useTreeRecordDelete(onSetError, (formKey, pluginName) => {
    recordUndo.dropRecord(formKey);
    const lower = pluginName.toLowerCase();
    openRecords.filter(r => r.matrix.FormKey === formKey && r.plugin.toLowerCase() === lower)
      .forEach(r => onCloseRecordTab(recordTabId(r)));
    void onRefreshMatrices([formKey]);
    onPluginsChanged();
  });
  const [browserOpen, setBrowserOpen] = useState(true);
  const { exportStatus, exportPlugin, exportSelected } = useRecordsExport({ recPicked, onSetError });
  const [pluginMenu, setPluginMenu] = useState<PluginMenuTarget | null>(null);
  const [fileMenu, setFileMenu] = useState<FileMenuAt>(null);
  const closePluginMenu = useCallback(() => setPluginMenu(null), []);
  const closeFileMenu = useCallback(() => setFileMenu(null), []);
  const reportStatus = (text: string) => { if (text.includes('\n')) onSetError(text); else onSetStatus?.(text); };
  const reloadAfterPluginAction = async () => { if (openRecord) await onReloadMatrix(); };
  const [headerPlugin, setHeaderPlugin] = useState<string | null>(null);
  const [seenLoading, setSeenLoading] = useState(recordLoading);
  if (recordLoading !== seenLoading) {
    setSeenLoading(recordLoading);
    if (recordLoading) setHeaderPlugin(null);
  }
  const [showBulkTable, setShowBulkTable] = useState(false);
  const { filterOpen, launchFilter, closeFilter, toggleFilter } = useLaunchFilter(startupFilter, treeMode);
  const { browserWidth, onBrowserResizeStart } = useBrowserWidth();

  return (
    <div className="records-workspace">
      <RecordsActionBar {...props} browserOpen={browserOpen} onToggleBrowser={() => setBrowserOpen(v => !v)}
        fileMenu={fileMenu} setFileMenu={setFileMenu} onBulkTable={() => setShowBulkTable(true)} />

      <div className="records-body">
        {browserOpen && (
          <>
            <RecordsBrowser
              {...props}
              browserWidth={browserWidth}
              exportStatus={exportStatus}
              exportSelected={exportSelected}
              filterOpen={filterOpen}
              launchFilter={launchFilter}
              onToggleFilter={toggleFilter}
              onCloseFilter={closeFilter}
              onHeaderPluginChange={setHeaderPlugin}
              deleteTreeRecord={deleteTreeRecord}
              onPluginContextMenu={(plugin, x, y) => setPluginMenu({ plugin, x, y })}
              recordUndo={recordUndo}
            />
            <div className="records-resizer" onMouseDown={onBrowserResizeStart} />
          </>
        )}

        <RecordsEditorPane {...props} headerPlugin={headerPlugin} onHeaderPluginChange={setHeaderPlugin} recordUndo={recordUndo} />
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
          onPluginClosed={plugin => {
            const lower = plugin.toLowerCase();
            openRecords.filter(r => r.plugin.toLowerCase() === lower).forEach(r => onCloseRecordTab(recordTabId(r)));
            void onRefreshMatrices(openRecords.filter(r => r.plugin.toLowerCase() !== lower).map(r => r.matrix.FormKey));
          }}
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

function RecordsActionBar({
  treeMode, onChangeTreeMode, onOpenLoadGame, onScanConflicts, onScanBrokenRefs, brokenRefsScanning, onRefresh,
  browserOpen, onToggleBrowser, fileMenu, setFileMenu, onBulkTable,
}: RecordsWorkspaceProps & {
  browserOpen: boolean;
  onToggleBrowser: () => void;
  fileMenu: FileMenuAt;
  setFileMenu: (at: FileMenuAt) => void;
  onBulkTable: () => void;
}) {
  return (
    <div className="records-actionbar">
      <button
        type="button"
        className="records-toggle-btn"
        onClick={onToggleBrowser}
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
        <button type="button" className="sidebar-action-btn" onClick={onBulkTable} title="Bulk-edit records of one type in a table">
          Bulk Table
        </button>
        <button type="button" className="sidebar-action-btn" onClick={onRefresh}>Refresh</button>
      </div>
    </div>
  );
}
