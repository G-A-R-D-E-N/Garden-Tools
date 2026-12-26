import { Square } from 'lucide-react';
import { formatElapsed, redactText, type ToolInfo, type ToolStatus } from './debugTools';
import type { SuiteLive } from './useDebugRuns';

interface Props {
  status: ToolStatus | null;
  suiteLive: SuiteLive | null;
  tools: ToolInfo[];
  elapsedSec: number;
  onCancel: () => void;
  onStopSuite: (cancelCurrent: boolean) => void;
}

export function DebugRunBar({ status, suiteLive, tools, elapsedSec, onCancel, onStopSuite }: Props) {
  const active = status?.active === true;
  const runTool = tools.find(tool => tool.id === status?.toolId);
  const runningTitle = runTool?.title ?? status?.toolId ?? suiteLive?.title ?? 'Working';
  const cancellable = runTool?.cancellable === true;
  const progressText = active && status ? redactText(status.progress.text) : '';
  return (
    <div className="dt-runbar" aria-label="Run bar">
      <div className="dbg-run-head">
        {suiteLive ? `Suite ${suiteLive.label}: tool ${suiteLive.index} of ${suiteLive.total}` : 'Running'}: {runningTitle}
        <span className="dt-elapsed dbg-meta" aria-label="Elapsed time">{`Elapsed: ${formatElapsed(elapsedSec)}`}</span>
        <button className="sidebar-action-btn dt-run-btn" disabled={!active || !cancellable} onClick={onCancel}>
          <Square size={12} /> Cancel
        </button>
        {suiteLive && (
          <button className="sidebar-action-btn dt-run-btn" disabled={suiteLive.stopping} onClick={() => onStopSuite(active && cancellable)}>Stop suite</button>
        )}
      </div>
      {suiteLive?.stopping && <div className="dbg-hint">Stopping after the current tool finishes.</div>}
      {(active && status) && (
        <div className="dbg-result">
          {progressText || `Running ${runningTitle}...`}{status.progress.total > 0 ? ` (${status.progress.done}/${status.progress.total})` : ''}
          {status.progress.total > 0 && <progress className="dt-progress" value={status.progress.done} max={status.progress.total} />}
        </div>
      )}
    </div>
  );
}
