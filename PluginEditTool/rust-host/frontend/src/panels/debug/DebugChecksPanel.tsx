import { ListChecks, X, Square, RefreshCw } from 'lucide-react';
import { groupBoxes } from './debugChecksClient';
import { useDebugChecks, type DebugChecks } from './useDebugChecks';
import { DebugCheckBox } from './DebugCheckBox';
import { DebugCheckRun } from './DebugCheckRun';
import './DebugChecksPanel.css';

function ChecksHeader({ checks, onClose }: { checks: DebugChecks; onClose: () => void }) {
  const { canRun, active, off, baseRef, start } = checks;
  return (
    <div className="dbg-header">
      <span className="dbg-title-main"><ListChecks size={16} /> Debug checks</span>
      <div className="dbg-actions">
        <button className="sidebar-action-btn" disabled={!canRun} onClick={() => void start('all')}>Run all</button>
        <input className="dbg-base" value={baseRef} placeholder="base (origin/nomad/dev)" disabled={!canRun}
               onChange={e => checks.setBaseRef(e.target.value.trim())} title="Compare against this ref for Run changed" />
        <button className="sidebar-action-btn" disabled={!canRun} onClick={() => void start('changed', '', '', '', baseRef)}>
          Run changed
        </button>
        <button className="sidebar-action-btn" disabled={!active} onClick={() => void checks.cancel()}>
          <Square size={12} /> Cancel
        </button>
        <button className="sidebar-action-btn" disabled={off || active} onClick={() => void checks.refreshList()}>
          <RefreshCw size={12} /> Refresh
        </button>
      </div>
      <button className="dbg-close" onClick={onClose} title="Close" aria-label="Close debug checks"><X size={16} /></button>
    </div>
  );
}

export default function DebugChecksPanel({ onClose, pollMs = 1000 }: { onClose: () => void; pollMs?: number }) {
  const checks = useDebugChecks(pollMs);
  const { enabled, list, status, run, off, error, listError, pollError } = checks;
  const groups = list ? groupBoxes(list.boxes) : [];

  return (
    <div className="dbg-overlay" onClick={onClose}>
      <div className="dbg-modal glass-panel" role="dialog" aria-modal="true" aria-label="Debug checks" onClick={e => e.stopPropagation()}>
        <ChecksHeader checks={checks} onClose={onClose} />

        {off && (
          <div className="dbg-warn">Debug checks are off: start FO4IDE with FO4IDE_DEBUG_CHECKS=1.</div>
        )}
        {status && !status.scriptFound && !off && (
          <div className="dbg-warn">rdf.ps1 not found at {status.script}. Set RDF_SCRIPT to its full path.</div>
        )}
        {listError && <div className="dbg-warn">{listError}</div>}
        {error && <div className="dbg-warn">{error}</div>}
        {pollError && <div className="dbg-warn">{pollError}</div>}

        <div className="dbg-body">
          {run && run.kind !== '' && <DebugCheckRun run={run} checks={checks} />}

          {groups.map(([tag, boxes]) => (
            <div key={tag} className="dbg-group">
              <div className="dbg-group-title">{tag}</div>
              {boxes.map(box => <DebugCheckBox key={box.id} box={box} checks={checks} />)}
            </div>
          ))}
          {enabled === true && list && list.boxes.length === 0 && <div className="dbg-hint">rdf lists no boxes.</div>}
        </div>

        <div className="dbg-footer">
          {list?.resultsRoot ? `Results folder: ${list.resultsRoot}` : 'Results are written by rdf.ps1 on the data host.'}
        </div>
      </div>
    </div>
  );
}
