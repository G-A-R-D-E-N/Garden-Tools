import { Database, FileBox, X, Zap } from 'lucide-react';
import RecordView, { type RecordTab } from '../panels/record/RecordView';
import type { SearchHit } from '../core/backend';
import MastersPanel from '../panels/plugin/MastersPanel';
import CompareView from './CompareView';
import type { CompareView as CompareViewData } from './useConflictBatch';
import { recordTabId, type McpLiveMsg, type OpenRecordItem } from './recordsWorkspaceTypes';
import type { RecordUndo } from '../panels/record/recordUndo';

export type { RecordTab } from '../panels/record/RecordView';

export interface RecordsEditorPaneProps {
  headerPlugin: string | null;
  onHeaderPluginChange: (plugin: string | null) => void;
  openRecords: OpenRecordItem[];
  activeKey: string;
  onSelectRecordTab: (formKey: string) => void;
  onCloseRecordTab: (formKey: string) => void;
  recordLoading: boolean;
  openRecord: OpenRecordItem | null;
  recordTab: RecordTab;
  onRecordTabChange: (tab: RecordTab) => void;
  onReloadMatrix: () => Promise<void>;
  onOpenByFormKey: (formKey: string, plugin: string) => Promise<void>;
  aiHighlightField: string;
  aiHighlightSeq: number;
  onPluginsChanged: () => void;
  recPicked: SearchHit[];
  onSetError: (value: string) => void;
  recordUndo: RecordUndo;
  compareView: CompareViewData | null;
  onCloseCompareView: () => void;
  mcpFeed: McpLiveMsg[];
  mcpActive: boolean;
  onClearMcpFeed: () => void;
}

export default function RecordsEditorPane({
  headerPlugin, onHeaderPluginChange, openRecords, activeKey, onSelectRecordTab,
  onCloseRecordTab, recordLoading, openRecord, recordTab, onRecordTabChange,
  onReloadMatrix, onOpenByFormKey, aiHighlightField, aiHighlightSeq, onPluginsChanged,
  recPicked, onSetError, recordUndo, compareView, onCloseCompareView, mcpFeed,
  mcpActive, onClearMcpFeed,
}: RecordsEditorPaneProps) {
  return (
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
              onClick={e => { e.stopPropagation(); onHeaderPluginChange(null); }}
            >
              <X size={14} />
            </button>
          </div>
        )}
        {openRecords.length === 0 && !headerPlugin ? (
          <div className="editor-tab active">
            <Zap size={14} color="#F44747" /> Welcome
          </div>
        ) : openRecords.map(r => {
          const id = recordTabId(r);
          const shared = openRecords.some(other => other !== r && other.matrix.FormKey === r.matrix.FormKey);
          return (
            <div
              key={id}
              className={`editor-tab ${!headerPlugin && id === activeKey ? 'active' : ''}`}
              onClick={() => { onHeaderPluginChange(null); onSelectRecordTab(id); }}
              title={`${r.matrix.FormKey} - ${r.plugin}`}
            >
              <Database size={14} color="#569CD6" />
              <span className="editor-tab-label">{shared ? `${r.title} (${r.plugin})` : r.title}</span>
              <button
                type="button"
                className="tab-close"
                title="Close"
                onClick={e => { e.stopPropagation(); onCloseRecordTab(id); }}
              >
                <X size={14} />
              </button>
            </div>
          );
        })}
      </div>

      <div className={`editor-content ${(openRecord || headerPlugin) && !recordLoading ? 'has-record' : ''}`}>
        {compareView && <CompareView view={compareView} onClose={onCloseCompareView} />}
        {headerPlugin ? (
          <MastersPanel
            embedded
            key={headerPlugin}
            initialPlugin={headerPlugin}
            onClose={() => onHeaderPluginChange(null)}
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
  );
}
