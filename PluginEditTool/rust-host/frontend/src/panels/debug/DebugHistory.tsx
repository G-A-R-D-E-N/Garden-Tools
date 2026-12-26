import {
  BANNER, aggregateVerdict, flattenRuns, redactText, runVerdict, sessionReport, summariseRuns,
  type RunRecord,
} from './debugTools';
import { ReportActions, SummaryLine, VerdictBadge } from './DebugToolsComponents';
import { DebugRunView, type ReportTarget } from './DebugRunView';
import type { SuiteRun } from './useDebugRuns';

export type HistorySel = { kind: 'run'; runId: string } | { kind: 'suite'; id: string } | null;

const SUITE_STOPPED_NOTE = 'Suite was cancelled: the tools after the stop did not run';

interface HistoryProps {
  history: RunRecord[];
  suites: SuiteRun[];
  sel: HistorySel;
  onSelect: (sel: HistorySel) => void;
}

export function DebugHistoryList({ history, suites, sel, onSelect }: HistoryProps) {
  return (
    <div className="dt-left" role="navigation" aria-label="Run history">
      {history.length === 0 && suites.length === 0 && <div className="dbg-hint">No runs yet this session.</div>}
      {suites.length > 0 && <div className="dbg-group-title">Suites</div>}
      {suites.map(suite => (
        <button key={suite.id} className={`dt-tree-item${sel?.kind === 'suite' && sel.id === suite.id ? ' selected' : ''}`}
                aria-label={`Open suite: ${suite.label}`} onClick={() => onSelect({ kind: 'suite', id: suite.id })}>
          <VerdictBadge verdict={aggregateVerdict(suite.records, suite.notRun)} />
          <span className="dt-tree-title">{`Suite: ${suite.label}`}</span>
        </button>
      ))}
      {history.length > 0 && <div className="dbg-group-title">Runs</div>}
      {history.map(run => (
        <button key={run.runId} className={`dt-tree-item${sel?.kind === 'run' && sel.runId === run.runId ? ' selected' : ''}`}
                aria-label={`Open run ${run.runId}: ${run.title}`} onClick={() => onSelect({ kind: 'run', runId: run.runId })}>
          <VerdictBadge verdict={runVerdict(run)} />
          <span className="dt-tree-title">{run.title}</span>
          <span className="dbg-meta">{new Date(run.at).toLocaleTimeString()}</span>
        </button>
      ))}
    </div>
  );
}

function SuiteView({ suite, report, onSelect }: { suite: SuiteRun; report: ReportTarget; onSelect: (sel: HistorySel) => void }) {
  const sum = summariseRuns(suite.records, suite.notRun);
  const v = sum.verdicts;
  const suiteInput = () => {
    const label = suite.contextWarning
      ? `suite ${suite.label} (context refresh failed; using last known context)`
      : `suite ${suite.label}`;
    return sessionReport(suite.context ?? report.context, suite.records, suite.notRun, label);
  };
  return (
    <div className="dt-suite-view">
      <div className="dbg-box-row">
        <span className="dbg-title">{`Suite: ${redactText(suite.label)}`}</span>
        <VerdictBadge verdict={aggregateVerdict(suite.records, suite.notRun)} />
        <ReportActions scope="suite report" base={`fo4ide-suite-${suite.label}`} build={suiteInput} onError={report.onError} />
      </div>
      {suite.contextWarning && <div className="dbg-warn">{redactText(suite.contextWarning)}</div>}
      {suite.stopped && <div className="dt-banner" role="status">{SUITE_STOPPED_NOTE}</div>}
      <div className="dt-banner" role="note">{BANNER}</div>
      <div className="dbg-meta">{`Tools run: ${sum.runs} | Not run: ${sum.notRun} (never counted as passed)`}</div>
      <div className="dbg-meta">
        {`Runs: pass ${v.pass} | pass (structural only) ${v.structural} | fail ${v.fail} | cancelled ${v.cancelled} | unverified ${v.unverified} | incomplete ${v.incomplete} | no results ${v.empty}`}
      </div>
      <SummaryLine results={flattenRuns(suite.records)} />
      <div className="dbg-group-title">{`Runs (${suite.records.length})`}</div>
      {suite.records.map(run => (
        <button key={run.runId} className="dt-tree-item" aria-label={`Show result of ${run.title}`}
                onClick={() => onSelect({ kind: 'run', runId: run.runId })}>
          <VerdictBadge verdict={runVerdict(run)} />
          <span className="dt-tree-title">{run.title}</span>
        </button>
      ))}
      {suite.notRun.length > 0 && <div className="dbg-group-title">{`Not run (${suite.notRun.length})`}</div>}
      <ul className="dt-notrun">
        {suite.notRun.map(item => <li key={item.toolId}>{redactText(`${item.title}: ${item.reason}`)}</li>)}
      </ul>
    </div>
  );
}

export function DebugHistoryView({ history, suites, sel, onSelect, report }: HistoryProps & { report: ReportTarget }) {
  if (sel?.kind === 'suite') {
    const suite = suites.find(entry => entry.id === sel.id);
    if (suite) return <SuiteView suite={suite} report={report} onSelect={onSelect} />;
  }
  if (sel?.kind === 'run') {
    const run = history.find(entry => entry.runId === sel.runId);
    if (run) return <DebugRunView run={run} heading="Run" report={report} />;
  }
  return <div className="dbg-hint">Pick a run or a suite to reopen its result.</div>;
}
