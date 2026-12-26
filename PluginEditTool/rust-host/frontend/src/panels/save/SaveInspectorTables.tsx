import { useMemo } from 'react';
import { RotateCcw, Skull, Undo2 } from 'lucide-react';
import type { SaveAnalysis } from '../../core/hosts/save';
import { compileSearchMatcher, formatBytes, formatPluginIndex } from './saveClient';

export interface TableFilter {
  matcher: ReturnType<typeof compileSearchMatcher>;
  issuesOnly: boolean;
}

export interface ThreadControls {
  terminatedThreadIds: Set<number>;
  onToggleTerminateThread: (threadId: number) => void;
  onTerminateThreadNow: (threadId: number) => void;
  busy: boolean;
}

export interface GlobalControls {
  editedGlobals: Record<number, string>;
  onEditGlobal: (formId: number, rawValue: string) => void;
  onResetGlobal: (formId: number) => void;
  busy: boolean;
}

export function ScriptsTable({ scripts, filter }: { scripts: SaveAnalysis['scripts']; filter: TableFilter }) {
  const { matcher, issuesOnly } = filter;
  const filteredScripts = useMemo(
    () => scripts.filter((script) => {
      if (issuesOnly && !script.undefined && script.unattachedCount === 0) return false;
      return matcher.match(`${script.name} ${script.type}`);
    }),
    [scripts, issuesOnly, matcher],
  );

  return (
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
  );
}

export function ThreadsTable({ activeThreads, matcher, controls }: {
  activeThreads: SaveAnalysis['activeThreads']; matcher: TableFilter['matcher']; controls: ThreadControls;
}) {
  const { terminatedThreadIds, onToggleTerminateThread, onTerminateThreadNow, busy } = controls;
  const filteredThreads = useMemo(
    () => activeThreads.filter((thread) => {
      const frameText = (Array.isArray(thread.frames) ? thread.frames : [])
        .map((frame) => `${frame.scriptName} ${frame.baseName} ${frame.stateName}`)
        .join(' ');
      return matcher.match(`${thread.threadId} ${frameText}`);
    }),
    [activeThreads, matcher],
  );

  return (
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
  );
}

export function GlobalsTable({ globals, filter, controls }: { globals: SaveAnalysis['globals']; filter: TableFilter; controls: GlobalControls }) {
  const { matcher, issuesOnly } = filter;
  const { editedGlobals, onEditGlobal, onResetGlobal, busy } = controls;
  const filteredGlobals = useMemo(
    () => globals.filter((entry) => {
      if (issuesOnly && editedGlobals[entry.formId] === undefined) return false;
      return matcher.match(`${entry.formIdHex} ${entry.formId} ${entry.value}`);
    }),
    [globals, editedGlobals, issuesOnly, matcher],
  );

  return (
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
  );
}

export function PluginsTable({ analysis, plugins, filter }: { analysis: SaveAnalysis; plugins: SaveAnalysis['plugins']; filter: TableFilter }) {
  const { matcher, issuesOnly } = filter;
  const filteredPlugins = useMemo(
    () => plugins.filter((plugin) => {
      if (issuesOnly && !plugin.missing) return false;
      const slot = formatPluginIndex(plugin.index, plugin.isLight);
      return matcher.match(`${slot} ${plugin.name} ${plugin.isLight ? 'esl light' : 'full'}`);
    }),
    [plugins, issuesOnly, matcher],
  );

  return (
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
                ) : analysis.pluginCheck.available ? (
                  <span className="save-tag save-tag-ok">Active</span>
                ) : (
                  <span className="save-tag save-tag-muted">Not checked</span>
                )}
              </td>
            </tr>
          ))
        )}
      </tbody>
    </table>
  );
}

export function ChangeFormsTable({ analysis, changeForms, filter }: {
  analysis: SaveAnalysis; changeForms: SaveAnalysis['changeForms']; filter: TableFilter;
}) {
  const { matcher, issuesOnly } = filter;
  const filteredChangeForms = useMemo(
    () => changeForms.filter((form) => {
      if (issuesOnly && !form.orphan) return false;
      return matcher.match(`${form.formIdHex} type:${form.formType} flags:${form.changeFlags}`);
    }),
    [changeForms, issuesOnly, matcher],
  );

  return (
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
  );
}
