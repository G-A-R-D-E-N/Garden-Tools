import {
  CANCELLED_NOTE, redactText, runVerdict,
  type DiagContext, type DiagReportInput, type RunRecord,
} from './debugTools';
import { ReportActions, ResultList, VerdictBadge } from './DebugToolsComponents';

export interface ReportTarget {
  context: DiagContext | null;
  onError: (message: string) => void;
}

export function DebugRunView({ run, heading, report }: { run: RunRecord; heading: string; report: ReportTarget }) {
  const runInput = (): DiagReportInput =>
    ({ context: report.context, results: run.results, toolId: run.toolId, error: run.error, cancelled: run.cancelled });
  return (
    <div className="dt-run-view">
      <div className="dbg-box-row">
        <span className="dbg-title">{`${heading}: ${redactText(run.title)} (run ${run.runId})`}</span>
        <VerdictBadge verdict={runVerdict(run)} />
        <span className="dbg-meta">{new Date(run.at).toLocaleTimeString()}</span>
        <ReportActions scope="report" base={`fo4ide-${run.toolId || 'diagnostics'}`} build={runInput} onError={report.onError} />
      </div>
      {run.cancelled && <div className="dt-banner" role="status">{CANCELLED_NOTE}</div>}
      {run.error && <div className="dbg-warn">{redactText(run.error)}</div>}
      {run.results.length > 0 && <ResultList results={run.results} />}
    </div>
  );
}
