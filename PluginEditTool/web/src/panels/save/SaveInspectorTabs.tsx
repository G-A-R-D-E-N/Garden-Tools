import { useMemo, useState } from 'react';
import { RotateCcw, Search, Skull, Undo2 } from 'lucide-react';
import type { SaveAnalysis } from '../../core/hosts/save';
import { compileSearchMatcher, formatBytes, formatPluginIndex } from './saveClient';
import type { InspectorTab } from './saveClient';

interface SaveInspectorTabsProps {
  analysis: SaveAnalysis;
  activeTab: InspectorTab;
  onTabChange: (tab: InspectorTab) => void;
  terminatedThreadIds: Set<number>;
  onToggleTerminateThread: (threadId: number) => void;
  onTerminateThreadNow: (threadId: number) => void;
  editedGlobals: Record<number, string>;
  onEditGlobal: (formId: number, rawValue: string) => void;
  onResetGlobal: (formId: number) => void;
  busy: boolean;
}

export default function SaveInspectorTabs({
  analysis,
  activeTab,
  onTabChange,
  terminatedThreadIds,
  onToggleTerminateThread,
  onTerminateThreadNow,
  editedGlobals,
  onEditGlobal,
  onResetGlobal,
  busy,
}: SaveInspectorTabsProps) {
  const [searchQuery, setSearchQuery] = useState('');
  const [useRegex, setUseRegex] = useState(false);
  const [issuesOnly, setIssuesOnly] = useState(false);

  const matcher = useMemo(
    () => compileSearchMatcher(searchQuery, useRegex),
    [searchQuery, useRegex],
  );

  const filteredScripts = useMemo(
    () => analysis.scripts.filter((script) => {
      if (issuesOnly && !script.undefined && script.unattachedCount === 0) return false;
      return matcher.match(`${script.name} ${script.type}`);
    }),
    [analysis.scripts, issuesOnly, matcher],
  );

  const filteredThreads = useMemo(
    () => analysis.activeThreads.filter((thread) => {
      const frameText = thread.frames
        .map((frame) => `${frame.scriptName} ${frame.baseName} ${frame.stateName}`)
        .join(' ');
      return matcher.match(`${thread.threadId} ${frameText}`);
    }),
    [analysis.activeThreads, matcher],
  );

  const filteredGlobals = useMemo(
    () => analysis.globals.filter((entry) => {
      if (issuesOnly && editedGlobals[entry.formId] === undefined) return false;
      return matcher.match(`${entry.formIdHex} ${entry.formId} ${entry.value}`);
    }),
    [analysis.globals, editedGlobals, issuesOnly, matcher],
  );

  const filteredPlugins = useMemo(
    () => analysis.plugins.filter((plugin) => {
      if (issuesOnly && !plugin.missing) return false;
      const slot = formatPluginIndex(plugin.index, plugin.isLight);
      return matcher.match(`${slot} ${plugin.name} ${plugin.isLight ? 'esl light' : 'full'}`);
    }),
    [analysis.plugins, issuesOnly, matcher],
  );

  const filteredChangeForms = useMemo(
    () => analysis.changeForms.filter((form) => {
      if (issuesOnly && !form.orphan) return false;
      return matcher.match(`${form.formIdHex} type:${form.formType} flags:${form.changeFlags}`);
    }),
    [analysis.changeForms, issuesOnly, matcher],
  );

  const tabs: Array<{ id: InspectorTab; label: string; count: number }> = [
    { id: 'scripts', label: 'Scripts', count: analysis.scripts.length },
    { id: 'threads', label: 'Active Threads', count: analysis.activeThreads.length },
    { id: 'globals', label: 'Globals', count: analysis.globals.length },
    { id: 'plugins', label: 'Plugins', count: analysis.plugins.length },
    { id: 'changeForms', label: 'ChangeForms', count: analysis.health.changeFormCount },
  ];

  return (
    <section className="save-inspector" aria-label="Save inspector">
      <div className="save-inspector-header">
        <div className="save-tab-strip" role="tablist">
          {tabs.map((tab) => (
            <button
              key={tab.id}
              type="button"
              role="tab"
              aria-selected={activeTab === tab.id}
              className={`save-tab-btn ${activeTab === tab.id ? 'save-tab-active' : ''}`}
              onClick={() => onTabChange(tab.id)}
            >
              <span>{tab.label}</span>
              <span className="save-tab-count">{tab.count.toLocaleString()}</span>
            </button>
          ))}
        </div>

        <div className="save-search-bar">
          <div className="save-search-input-wrap">
            <Search size={14} className="save-search-icon" />
            <input
              type="text"
              className="save-search-input"
              placeholder={useRegex ? 'Filter by regex...' : 'Search current tab...'}
              aria-label="Search save inspector"
              value={searchQuery}
              onChange={(event) => setSearchQuery(event.target.value)}
            />
          </div>
          <label className="save-inline-toggle" title="Use regular expression search">
            <input
              type="checkbox"
              checked={useRegex}
              onChange={(event) => setUseRegex(event.target.checked)}
            />
            <span>Regex</span>
          </label>
          <label className="save-inline-toggle" title="Show only flagged or modified entries">
            <input
              type="checkbox"
              checked={issuesOnly}
              onChange={(event) => setIssuesOnly(event.target.checked)}
            />
            <span>Flagged only</span>
          </label>
        </div>
      </div>

      {matcher.error && (
        <div className="save-inline-error" role="alert">
          Invalid regex: {matcher.error}
        </div>
      )}

      <div className="save-table-wrap">
        {activeTab === 'scripts' && (
          <table className="save-table">
            <thead>
              <tr>
                <th>Script Name</th>
                <th>Base Type</th>
                <th>Members</th>
                <th>Instances</th>
                <th>Unattached</th>
                <th>Status</th>
              </tr>
            </thead>
            <tbody>
              {filteredScripts.length === 0 ? (
                <tr>
                  <td colSpan={6} className="save-empty-cell">No matching scripts.</td>
                </tr>
              ) : (
                filteredScripts.map((script, idx) => (
                  <tr
                    key={`${script.name}:${script.type}:${idx}`}
                    className={script.undefined || script.unattachedCount > 0 ? 'save-row-warn' : ''}
                  >
                    <td className="save-mono">{script.name}</td>
                    <td className="save-mono">{script.type || '-'}</td>
                    <td>{script.memberCount}</td>
                    <td>{script.instanceCount}</td>
                    <td>{script.unattachedCount}</td>
                    <td>
                      {script.undefined ? (
                        <span className="save-tag save-tag-danger">Undefined</span>
                      ) : script.unattachedCount > 0 ? (
                        <span className="save-tag save-tag-warn">Unattached</span>
                      ) : (
                        <span className="save-tag save-tag-ok">Healthy</span>
                      )}
                    </td>
                  </tr>
                ))
              )}
            </tbody>
          </table>
        )}

        {activeTab === 'threads' && (
          <table className="save-table">
            <thead>
              <tr>
                <th>Thread ID</th>
                <th>Stack</th>
                <th>Top Frame</th>
                <th>Frames</th>
                <th>Action</th>
              </tr>
            </thead>
            <tbody>
              {filteredThreads.length === 0 ? (
                <tr>
                  <td colSpan={5} className="save-empty-cell">No matching active threads.</td>
                </tr>
              ) : (
                filteredThreads.map((thread) => {
                  const queued = terminatedThreadIds.has(thread.threadId);
                  const topFrame = thread.frames[0];
                  return (
                    <tr key={thread.threadId} className={queued ? 'save-row-danger' : ''}>
                      <td className="save-mono">#{thread.threadId}</td>
                      <td>{thread.hasStack ? `Flags 0x${thread.stackFlags.toString(16)}` : 'No stack'}</td>
                      <td className="save-mono">
                        {topFrame
                          ? `${topFrame.scriptName}.${topFrame.baseName} [${topFrame.stateName || 'default'}] @ ${topFrame.instructionPointer}`
                          : '-'}
                      </td>
                      <td>{thread.frameCount}</td>
                      <td className="save-actions-cell">
                        <button
                          type="button"
                          className="button save-btn-sm"
                          disabled={busy}
                          onClick={() => onToggleTerminateThread(thread.threadId)}
                        >
                          {queued ? (
                            <>
                              <Undo2 size={13} />
                              <span>Keep</span>
                            </>
                          ) : (
                            <span>Queue Kill</span>
                          )}
                        </button>
                        <button
                          type="button"
                          className="button save-btn-sm save-btn-danger"
                          disabled={busy}
                          onClick={() => onTerminateThreadNow(thread.threadId)}
                        >
                          <Skull size={13} />
                          <span>Terminate Thread</span>
                        </button>
                      </td>
                    </tr>
                  );
                })
              )}
            </tbody>
          </table>
        )}

        {activeTab === 'globals' && (
          <table className="save-table">
            <thead>
              <tr>
                <th>FormID</th>
                <th>Saved Value</th>
                <th>New Value</th>
                <th>Status</th>
              </tr>
            </thead>
            <tbody>
              {filteredGlobals.length === 0 ? (
                <tr>
                  <td colSpan={4} className="save-empty-cell">No matching global variables.</td>
                </tr>
              ) : (
                filteredGlobals.map((entry) => {
                  const staged = editedGlobals[entry.formId];
                  const isEdited = staged !== undefined;
                  return (
                    <tr key={entry.formId} className={isEdited ? 'save-row-edited' : ''}>
                      <td className="save-mono">{entry.formIdHex}</td>
                      <td className="save-mono">{entry.value}</td>
                      <td className="save-global-edit-cell">
                        <input
                          type="number"
                          step="any"
                          className="save-global-input"
                          aria-label={`Global ${entry.formIdHex} value`}
                          value={isEdited ? staged : String(entry.value)}
                          disabled={busy}
                          onChange={(event) => onEditGlobal(entry.formId, event.target.value)}
                        />
                        {isEdited && (
                          <button
                            type="button"
                            className="button save-btn-sm"
                            title="Revert global edit"
                            disabled={busy}
                            onClick={() => onResetGlobal(entry.formId)}
                          >
                            <RotateCcw size={12} />
                          </button>
                        )}
                      </td>
                      <td>
                        {isEdited ? (
                          <span className="save-tag save-tag-info">Modified</span>
                        ) : (
                          <span className="save-tag save-tag-ok">Unchanged</span>
                        )}
                      </td>
                    </tr>
                  );
                })
              )}
            </tbody>
          </table>
        )}

        {activeTab === 'plugins' && (
          <table className="save-table">
            <thead>
              <tr>
                <th>Slot</th>
                <th>Plugin Name</th>
                <th>Kind</th>
                <th>Load Order Status</th>
              </tr>
            </thead>
            <tbody>
              {filteredPlugins.length === 0 ? (
                <tr>
                  <td colSpan={4} className="save-empty-cell">No matching plugins.</td>
                </tr>
              ) : (
                filteredPlugins.map((plugin) => (
                  <tr
                    key={`${plugin.isLight ? 'L' : 'F'}:${plugin.index}:${plugin.name}`}
                    className={plugin.missing ? 'save-row-danger' : ''}
                  >
                    <td className="save-mono">{formatPluginIndex(plugin.index, plugin.isLight)}</td>
                    <td className="save-mono">{plugin.name}</td>
                    <td>{plugin.isLight ? 'Light (ESL)' : 'Full (ESM/ESP)'}</td>
                    <td>
                      {plugin.missing ? (
                        <span className="save-tag save-tag-danger">Missing from Load Order</span>
                      ) : analysis.activeLoadOrderCount > 0 ? (
                        <span className="save-tag save-tag-ok">Active</span>
                      ) : (
                        <span className="save-tag save-tag-muted">No MO2 Load Order</span>
                      )}
                    </td>
                  </tr>
                ))
              )}
            </tbody>
          </table>
        )}

        {activeTab === 'changeForms' && (
          <>
            {analysis.changeFormsTruncated && (
              <div className="save-truncated-note">
                Showing first {analysis.changeForms.length.toLocaleString()} of{' '}
                {analysis.health.changeFormCount.toLocaleString()} ChangeForms.
              </div>
            )}
            <table className="save-table">
              <thead>
                <tr>
                  <th>FormID</th>
                  <th>Type</th>
                  <th>Flags</th>
                  <th>Version</th>
                  <th>Size</th>
                  <th>Status</th>
                </tr>
              </thead>
              <tbody>
                {filteredChangeForms.length === 0 ? (
                  <tr>
                    <td colSpan={6} className="save-empty-cell">No matching ChangeForms.</td>
                  </tr>
                ) : (
                  filteredChangeForms.map((form) => (
                    <tr key={form.index} className={form.orphan ? 'save-row-danger' : ''}>
                      <td className="save-mono">{form.formIdHex}</td>
                      <td>{form.formType}</td>
                      <td className="save-mono">0x{form.changeFlags.toString(16).toUpperCase()}</td>
                      <td>{form.version}</td>
                      <td>
                        {formatBytes(form.storedLength)}
                        {form.compressed ? ` (compressed -> ${formatBytes(form.uncompressedLength)})` : ''}
                      </td>
                      <td>
                        {form.orphan ? (
                          <span className="save-tag save-tag-danger">Orphan</span>
                        ) : (
                          <span className="save-tag save-tag-ok">Valid</span>
                        )}
                      </td>
                    </tr>
                  ))
                )}
              </tbody>
            </table>
          </>
        )}
      </div>
    </section>
  );
}
