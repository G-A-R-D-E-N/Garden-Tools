import { useEffect, useMemo, useState } from 'react';
import { redactText, sessionReport, type ToolStatus } from './debugTools';
import { useSuiteGate } from './useSuiteGate';
import DebugOverview from './DebugOverview';
import type { McpLiveMsg } from '../../shell/RecordsWorkspace';
import { useToolRuns } from './useToolRuns';
import './DebugChecksPanel.css';
import './DebugToolsPanel.css';

import { ContextCard, Inventory, ReportActions, ResultList, RunDot, SummaryLine, VerdictBadge } from './DebugToolsComponents';
import { DebugHistoryList, DebugHistoryView, type HistorySel } from './DebugHistory';
import { DebugRunBar } from './DebugRunBar';
import { DebugToolDetail } from './DebugToolViews';
import { DebugToolTree } from './DebugToolTree';
import { DebugToolsHeader, type Tab } from './DebugToolsHeader';
import { useDebugData } from './useDebugData';
import { useSuiteRunner, useToolLauncher, type SuiteLive } from './useDebugRuns';
import { useElapsed } from './useElapsed';
import { useToolForm } from './useToolForm';
import { useToolTree } from './useToolTree';
export { ContextCard, Inventory, ReportActions, ResultList, RunDot, SummaryLine, VerdictBadge };

function runKey(status: ToolStatus | null, suiteLive: SuiteLive | null): string {
  if (status?.active === true) return `run|${status.runId ?? ''}|${status.toolId ?? ''}`;
  return suiteLive ? `suite|${suiteLive.index}|${suiteLive.title}` : '';
}

export default function DebugToolsPanel({ onClose, onOpenChecks, pollMs = 1000, openTabs, mcpFeed, mcpActive }: {
  onClose: () => void; onOpenChecks?: () => void; pollMs?: number;
  openTabs?: readonly string[]; mcpFeed?: readonly McpLiveMsg[]; mcpActive?: boolean;
}) {
  const [tab, setTab] = useState<Tab>('overview');
  const view = useToolTree();
  const [historySel, setHistorySel] = useState<HistorySel>(null);
  const [error, setError] = useState('');
  const suiteGate = useSuiteGate();
  const runs = useToolRuns({ pollMs, currentSuiteId: suiteGate.currentId, setError });
  const { status, history } = runs;
  const data = useDebugData(runs.rememberTools, runs.poll);
  const { problem, context, list, contextError, listError } = data;
  const hostOk = problem === '';

  const { requestStop } = suiteGate;
  useEffect(() => requestStop, [requestStop]);

  const groups = useMemo(() => list?.groups ?? [], [list]);
  const tools = useMemo(() => groups.flatMap(group => group.tools), [groups]);
  const form = useToolForm(tools, context, setError);
  const launcher = useToolLauncher({ form, context, refreshContext: data.refreshContext, runs, setError });
  const suite = useSuiteRunner({
    gate: suiteGate, form, refreshContext: data.refreshContext, runs, launcher, setError,
    onFinished: id => { setHistorySel({ kind: 'suite', id }); setTab('history'); },
  });
  const { suites, suiteLive, busy } = suite;
  const active = status?.active === true;
  const elapsedSec = useElapsed(runKey(status, suiteLive));

  const selected = tools.find(tool => tool.id === view.selectedId) ?? null;
  const report = { context, onError: setError };
  const sessionInput = () => sessionReport(context, [...history].reverse(), suites.flatMap(entry => entry.notRun), 'session');
  const openTool = (toolId: string) => { view.setSelectedId(toolId); setTab('tools'); };

  return (
    <div className="dt-workspace" role="region" aria-label="Debug tools">
      <DebugToolsHeader tab={tab} onTab={setTab} historyCount={history.length} sessionInput={sessionInput} onError={setError}
        onOpenChecks={onOpenChecks} refresh={{ disabled: !hostOk || busy, run: () => void data.loadAll() }} onClose={onClose} />

      {problem && (
        <div className="dbg-warn">
          {redactText(`Debug tools are not available: ${problem}`)}
          <button className="sidebar-action-btn" onClick={data.retry}>Retry</button>
        </div>
      )}
      {[contextError, listError, error].map((message, i) => message && <div key={i} className="dbg-warn">{redactText(message)}</div>)}

      {hostOk && context && <ContextCard context={context} />}
      {(active || suiteLive) && (
        <DebugRunBar status={status} suiteLive={suiteLive} elapsedSec={elapsedSec} tools={tools}
          onCancel={() => void launcher.cancel()} onStopSuite={cancelCurrent => void suite.stopSuite(cancelCurrent)} />
      )}

      {tab === 'overview' ? (
        hostOk && <DebugOverview openTabs={openTabs} mcpFeed={mcpFeed} mcpActive={mcpActive} />
      ) : tab === 'inventory' ? (
        <div className="dt-page">{list && <Inventory rows={list.inventory} />}</div>
      ) : (
        <div className="dt-main">
          {tab === 'tools'
            ? <DebugToolTree view={view} groups={groups} tools={tools} history={history} suite={suite} hostOk={hostOk} listed={list !== null} onOpen={openTool} />
            : <DebugHistoryList history={history} suites={suites} sel={historySel} onSelect={setHistorySel} />}
          <div className="dt-centre" role="region" aria-label={tab === 'tools' ? 'Selected tool' : 'Run result'}>
            {tab !== 'tools' ? (
              <DebugHistoryView history={history} suites={suites} sel={historySel} onSelect={setHistorySel} report={report} />
            ) : selected ? (
              <DebugToolDetail tool={selected} form={form} loadOrder={context?.loadOrder ?? []} busy={busy}
                last={history.find(run => run.toolId === selected.id) ?? null} onStart={tool => void launcher.start(tool)} report={report} />
            ) : (
              <div className="dbg-hint">Pick a tool in the tree to set its parameters and run it, or use Run suite.</div>
            )}
          </div>
        </div>
      )}
    </div>
  );
}
