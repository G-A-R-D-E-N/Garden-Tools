import { Play, ChevronDown, ChevronRight, List } from 'lucide-react';
import { ageText, type CheckBox, type RunResult, type TestList } from './debugChecksClient';
import type { DebugChecks } from './useDebugChecks';

function metaText(box: CheckBox, now: number): string {
  const last = box.last;
  const live = last.status === 'RUNNING' ? box.running : null;
  if (last.status === 'NONE') return 'never run';
  return live ? [
    live.phase,
    live.current,
    live.total > 0 ? `${live.passed + live.failed + live.skipped}/${live.total}` : '',
    last.at ? ageText(last.at, now) : '',
  ].filter(Boolean).join('  ') : [
    last.sha.slice(0, 7),
    `${last.passed}/${last.total}`,
    last.skip > 0 ? `${last.skip} skipped` : '',
    `${last.seconds}s`,
    last.at ? ageText(last.at, now) : '',
    last.error,
  ].filter(Boolean).join('  ');
}

function isRunning({ active, run }: DebugChecks, box: CheckBox, result: RunResult | undefined): boolean {
  return active && run !== null &&
    (run.kind === 'box' ? run.box === box.id : run.tests.some(test => test.box === box.id) && !result);
}

interface DetailProps {
  box: CheckBox;
  checks: DebugChecks;
  failing: string[];
  excerpt: string | undefined;
  testList: TestList | undefined;
}

function BoxDetail({ box, checks, failing, excerpt, testList }: DetailProps) {
  return (
    <div className="dbg-detail">
      {failing.map(name => <div key={name} className="dbg-fail">{name}</div>)}
      {excerpt && <pre className="dbg-excerpt">{excerpt}</pre>}
      {testList && !testList.available && (
        <div className="dbg-hint">Tests are not listed: {testList.reason || 'unavailable'}</div>
      )}
      {testList?.available && testList.tests.map(name => (
        <div key={name} className="dbg-test">
          <span className="dbg-test-name">{name}</span>
          <button className="dbg-rerun" disabled={!checks.canRun} title="Run only this test" aria-label={`Run test ${name}`}
                  onClick={() => void checks.start('box', box.id, testList.tier, name)}>
            <Play size={12} />
          </button>
        </div>
      ))}
    </div>
  );
}

export function DebugCheckBox({ box, checks }: { box: CheckBox; checks: DebugChecks }) {
  const { canRun, tierFor } = checks;
  const last = box.last;
  const result = checks.run?.results.find(entry => entry.box === box.id);
  const failing = result?.detail?.failures.length ? result.detail.failures : last.failing;
  const testList = checks.testLists[box.id];
  const isOpen = checks.open[box.id] === true;
  const running = isRunning(checks, box, result);
  return (
    <div className="dbg-box">
      <div className="dbg-box-row">
        <button className="dbg-toggle" disabled={failing.length === 0 && !result?.detail?.excerpt && !testList}
                onClick={() => checks.setOpen(prev => ({ ...prev, [box.id]: !isOpen }))}
                title="Failing tests and the failure excerpt"
                aria-label={`Details of ${box.id}`} aria-expanded={isOpen}>
          {isOpen ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
        </button>
        <span className="dbg-id">{box.id}</span>
        <span className="dbg-title">{box.title}</span>
        <span className={`dbg-badge dbg-${(running ? 'RUNNING' : last.status).toLowerCase()}`}>
          {running ? 'RUNNING' : last.status}
        </span>
        <span className="dbg-meta">{metaText(box, checks.now)}</span>
        <select className="dbg-tier" value={tierFor(box)} disabled={!canRun} aria-label={`Tier of ${box.id}`}
                onChange={e => checks.setTiers(prev => ({ ...prev, [box.id]: e.target.value }))}>
          {box.tiers.map(tier => <option key={tier} value={tier}>{tier}</option>)}
        </select>
        <button className="dbg-rerun" disabled={!canRun || !tierFor(box)} title="List the tests of this tier" aria-label={`List tests of ${box.id}`}
                onClick={() => void checks.showTests(box)}>
          <List size={14} />
        </button>
        <button className="sidebar-action-btn" disabled={!canRun || !tierFor(box)}
                onClick={() => void checks.start('box', box.id, tierFor(box))}>
          <Play size={12} /> Run
        </button>
      </div>
      {isOpen && <BoxDetail box={box} checks={checks} failing={failing} excerpt={result?.detail?.excerpt} testList={testList} />}
    </div>
  );
}
