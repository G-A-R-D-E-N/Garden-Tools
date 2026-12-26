import { RefreshCw } from 'lucide-react';
import type { RunStatus, RunTest } from './debugChecksClient';
import type { DebugChecks } from './useDebugChecks';

function TestRow({ test, run, checks }: { test: RunTest; run: RunStatus; checks: DebugChecks }) {
  const box = test.box || run.box || '';
  const found = checks.list?.boxes.find(item => item.id === box);
  const tier = run.kind === 'box' ? run.tier : found ? checks.tierFor(found) : '';
  return (
    <div className="dbg-test">
      <span className={`dbg-badge dbg-${test.status.toLowerCase()}`}>{test.status}</span>
      <span className="dbg-test-name">{test.name}</span>
      <span className="dbg-meta">{test.seconds}s</span>
      <button className="dbg-rerun" disabled={!checks.canRun || !box || !tier} title="Re-run only this test" aria-label={`Re-run test ${test.name}`}
              onClick={() => void checks.start('box', box, tier, test.name)}>
        <RefreshCw size={12} />
      </button>
    </div>
  );
}

export function DebugCheckRun({ run, checks }: { run: RunStatus; checks: DebugChecks }) {
  const { active, now } = checks;
  const elapsed = run.startedMs > 0 ? Math.max(0, Math.round((now - run.startedMs) / 1000)) : 0;
  return (
    <div className="dbg-run">
      <div className="dbg-run-head">
        {active ? 'Running' : run.cancelled ? 'Cancelled' : 'Last run'}: {run.kind}
        {run.box ? ` ${run.box}` : ''}{run.tier ? `/${run.tier}` : ''}{run.test ? ` (${run.test})` : ''}
        {run.phase ? ` - ${run.phase}` : ''}
        {run.startedMs > 0 ? ` - ${elapsed}s` : ''}
        {!active && run.exitCode >= 0 ? ` - exit ${run.exitCode}` : ''}
      </div>
      {run.planSeen && (
        <div className="dbg-result">
          {run.plan.length > 0 ? `Plan: ${run.plan.join(', ')}` : 'No checks affected.'}
          {run.unknown ? ' (the change could not be mapped, so every box runs)' : ''}
        </div>
      )}
      {run.error && <div className="dbg-warn">{run.error}</div>}
      {run.results.map(result => (
        <div key={`${result.box}|${result.resultPath}`} className="dbg-result">{result.line}</div>
      ))}
      {run.tests.map(test => <TestRow key={`${test.box}|${test.name}`} test={test} run={run} checks={checks} />)}
      {run.log.length > 0 && <pre className="dbg-log">{run.log.join('\n')}</pre>}
    </div>
  );
}
