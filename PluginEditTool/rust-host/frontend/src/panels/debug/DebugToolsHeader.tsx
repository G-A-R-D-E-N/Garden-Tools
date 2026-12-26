import { Wrench, X, RefreshCw, ListChecks } from 'lucide-react';
import type { DiagReportInput } from './debugTools';
import { ReportActions } from './DebugToolsComponents';

export type Tab = 'overview' | 'tools' | 'history' | 'inventory';

interface Props {
  tab: Tab;
  onTab: (tab: Tab) => void;
  historyCount: number;
  sessionInput: () => DiagReportInput;
  onError: (message: string) => void;
  onOpenChecks?: () => void;
  refresh: { disabled: boolean; run: () => void };
  onClose: () => void;
}

export function DebugToolsHeader({ tab, onTab, historyCount, sessionInput, onError, onOpenChecks, refresh, onClose }: Props) {
  return (
    <div className="dbg-header">
      <span className="dbg-title-main"><Wrench size={16} /> Debug tools</span>
      <div className="dbg-actions" role="tablist">
        <button className="sidebar-action-btn" role="tab" aria-selected={tab === 'overview'} onClick={() => onTab('overview')}>Overview</button>
        <button className="sidebar-action-btn" role="tab" aria-selected={tab === 'tools'} onClick={() => onTab('tools')}>Tools</button>
        <button className="sidebar-action-btn" role="tab" aria-selected={tab === 'history'} onClick={() => onTab('history')}>
          {`Run history (${historyCount})`}
        </button>
        <button className="sidebar-action-btn" role="tab" aria-selected={tab === 'inventory'} onClick={() => onTab('inventory')}>
          Capability inventory
        </button>
      </div>
      <ReportActions scope="session report" base="fo4ide-session" build={sessionInput} disabled={historyCount === 0} onError={onError} />
      <div className="dbg-actions">
        {onOpenChecks && (
          <button className="sidebar-action-btn" onClick={onOpenChecks}><ListChecks size={12} /> Debug checks</button>
        )}
        <button className="sidebar-action-btn" disabled={refresh.disabled} onClick={refresh.run}>
          <RefreshCw size={12} /> Refresh
        </button>
      </div>
      <button className="dbg-close" onClick={onClose} title="Close" aria-label="Close debug tools"><X size={16} /></button>
    </div>
  );
}
