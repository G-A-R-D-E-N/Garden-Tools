import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { Wrench, X, Play, Square, RefreshCw, ChevronDown, ChevronRight, ListChecks, Search } from 'lucide-react';
import {
  BANNER, CANCELLED_NOTE, STATUS_ORDER, STRUCTURAL_LABEL, VERDICT_LABELS, aggregateVerdict, cancelRun, debugToolsProblem,
  diagReportJson, diagReportText, filterGroups, flattenRuns, isDryRun, isStructuralOnly, loadContext, loadList,
  outputDirProblem, planSuite, redactSetting, redactText, runQueue, runVerdict, sessionReport, startRun, summarise,
  summariseRuns,
  type DiagContext, type DiagReportInput, type DiagResult, type DiagSide, type DiagStatus, type InventoryRow, type NotRun,
  type RunRecord, type RunVerdict, type ToolInfo, type ToolList, type ToolParam,
} from './debugTools';
import { getArchive } from '../../core/backend';
import { useSuiteGate } from './useSuiteGate';
import DebugOverview from './DebugOverview';
import type { McpLiveMsg } from '../../Shell/RecordsWorkspace';
import { useToolRuns } from './useToolRuns';
import { errorText } from '../../core/errors';
import './DebugChecksPanel.css';
import './DebugToolsPanel.css';

const SECTION_TITLES: Record<DiagStatus, string> = {
  fail: 'Failed', error: 'Errors', unverified: 'Unverified', pass: 'Passed',
  skip: 'Skipped (not passed)', unsupported: 'Unsupported (not passed)',
};

const SAMPLE_PATHS: Record<string, readonly string[]> = {
  nif: [
    'Meshes\\Architecture\\Buildings\\BldConcWall01.nif',
    'Meshes\\Props\\WoodCrate01.nif',
    'Meshes\\Actors\\Character\\CharacterAssets\\MaleHead.nif',
  ],
  dds: [
    'Textures\\Architecture\\Buildings\\BldConcWall01_d.DDS',
    'Textures\\Interface\\Objects\\PipBoy01_d.DDS',
  ],
  pex: [
    'Scripts\\ObjectReference.pex',
    'Scripts\\Actor.pex',
    'Scripts\\Quest.pex',
  ],
  strings: [
    'Strings\\Fallout4_en.STRINGS',
    'Strings\\Fallout4_en.DLSTRINGS',
    'Strings\\Fallout4_en.ILSTRINGS',
  ],
  sound: [
    'Sound\\FX\\UI\\UI_PipBoy_OK.wav',
    'Sound\\Voice\\Fallout4.esm\\PlayerVoiceFemale01\\0001D2A8_1.fuz',
  ],
  asset: [
    'Meshes\\Architecture\\Buildings\\BldConcWall01.nif',
    'Textures\\Architecture\\Buildings\\BldConcWall01_d.DDS',
    'Scripts\\ObjectReference.pex',
    'Strings\\Fallout4_en.STRINGS',
  ],
};

function sampleBucket(toolId: string, param: ToolParam): string {
  if (toolId === 'nif.verify' || toolId === 'nif.roundtrip' || /\bnif\b/i.test(param.label)) return 'nif';
  if (toolId === 'dds.inspect' || /\bdds\b/i.test(param.label)) return 'dds';
  if (toolId === 'pex.inspect' || /\bpex\b/i.test(param.label)) return 'pex';
  if (toolId === 'strings.inspect' || /\bstring/i.test(param.label)) return 'strings';
  if (toolId === 'audio.inspect' || /\bsound\b|\baudio\b/i.test(param.label)) return 'sound';
  return 'asset';
}

function defaultPlugin(loadOrder: string[]): string {
  if (loadOrder.length === 0) return '';
  const fallout4 = loadOrder.find(name => name.toLowerCase() === 'fallout4.esm');
  return fallout4 ?? loadOrder[0];
}

function defaultParamValue(tool: ToolInfo, param: ToolParam, context: DiagContext | null): string {
  if (!param.required) return '';
  if (param.kind === 'plugin') return defaultPlugin(context?.loadOrder ?? []);
  if (param.name === 'world' || /worldspace/i.test(param.label)) return 'Commonwealth';
  if (param.name === 'cell' || /cell form key/i.test(param.label)) return '0000DD6B:Fallout4.esm';
  if (param.name === 'family') return 'KEYM';
  if (param.kind === 'asset') return SAMPLE_PATHS[sampleBucket(tool.id, param)]?.[0] ?? '';
  return '';
}

function mergeDefaultValues(
  prev: Record<string, string>,
  tools: ToolInfo[],
  context: DiagContext | null,
): Record<string, string> {
  let next: Record<string, string> | null = null;
  for (const tool of tools) {
    for (const param of tool.params) {
      const key = `${tool.id}|${param.name}`;
      if (prev[key] !== undefined) continue;
      const fallback = defaultParamValue(tool, param, context);
      if (!fallback) continue;
      if (!next) next = { ...prev };
      next[key] = fallback;
    }
  }
  return next ?? prev;
}

function formatElapsed(seconds: number): string {
  if (seconds < 60) return `${seconds}s`;
  const mins = Math.floor(seconds / 60);
  const rem = seconds % 60;
  return `${mins}m ${String(rem).padStart(2, '0')}s`;
}

function download(name: string, content: string, type: string) {
  const url = URL.createObjectURL(new Blob([content], { type }));
  const a = document.createElement('a');
  a.href = url;
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export function RunDot({ verdict }: { verdict: RunVerdict | null }) {
  const label = verdict ? `Last run: ${VERDICT_LABELS[verdict].toLowerCase()}` : 'Not run yet';
  return <span role="img" aria-label={label} title={label} className={`dt-dot dt-v-${verdict ?? 'none'}`} />;
}

export const VerdictBadge = ({ verdict }: { verdict: RunVerdict }) => (
  <span className={`dbg-badge dt-vb dt-v-${verdict}`}>{VERDICT_LABELS[verdict]}</span>
);

export function ReportActions({ scope, base, build, disabled, onError }: {
  scope: string; base: string; build: () => DiagReportInput; disabled?: boolean; onError: (message: string) => void;
}) {
  const copy = async () => {
    try {
      await navigator.clipboard.writeText(diagReportText(build()));
    } catch (e) {
      onError(errorText(e));
    }
  };
  const file = base.replace(/[^\w.-]+/g, '_');
  return (
    <span className="dt-report-actions">
      <button className="sidebar-action-btn dt-run-btn" disabled={disabled} onClick={() => void copy()}>{`Copy ${scope}`}</button>
      <button className="sidebar-action-btn dt-run-btn" disabled={disabled} aria-label={`Export ${scope} .txt`}
              onClick={() => download(`${file}.txt`, diagReportText(build()), 'text/plain')}>Export .txt</button>
      <button className="sidebar-action-btn dt-run-btn" disabled={disabled} aria-label={`Export ${scope} .json`}
              onClick={() => download(`${file}.json`, diagReportJson(build()), 'application/json')}>Export .json</button>
    </span>
  );
}

const cell = (side: DiagSide | null, field: keyof DiagSide) => (side ? redactText(side[field]) || '-' : '-');

function ResultCard({ result }: { result: DiagResult }) {
  const { left, right } = result;
  return (
    <div className="dt-result">
      <div className="dbg-box-row">
        <span className={`dbg-badge dbg-${result.status}`}>{result.status.toUpperCase()}</span>
        <span className="dbg-title">{redactText(result.title)}</span>
        <span className="dbg-meta">{result.durationMs > 0 ? `${result.durationMs} ms` : ''}</span>
      </div>
      <div className="dt-chips">
        {result.evidence.map(kind => <span key={kind} className="dt-chip">{kind}</span>)}
        {isStructuralOnly(result) && <span className="dt-chip dt-chip-warn">{STRUCTURAL_LABEL}</span>}
      </div>
      {(left || right) && (
        <table className="dt-table dt-compare">
          <thead><tr><th /><th>Left</th><th>Right</th></tr></thead>
          <tbody>
            <tr><th>Label</th><td>{cell(left, 'label')}</td><td>{cell(right, 'label')}</td></tr>
            <tr><th>Source</th><td>{cell(left, 'source')}</td><td>{cell(right, 'source')}</td></tr>
            <tr><th>Value</th><td>{cell(left, 'value')}</td><td>{cell(right, 'value')}</td></tr>
          </tbody>
        </table>
      )}
      {result.diffs.length > 0 && (
        <ul className="dt-diffs">{result.diffs.map((diff, i) => <li key={`${i}|${diff}`}>{redactText(diff)}</li>)}</ul>
      )}
      {result.detail && <pre className="dbg-excerpt">{redactText(result.detail)}</pre>}
      {result.outputs.map((path, i) => <div key={`${i}|${path}`} className="dbg-meta">{`Output: ${redactText(path)}`}</div>)}
    </div>
  );
}

export function SummaryLine({ results }: { results: DiagResult[] }) {
  const sum = summarise(results);
  return (
    <div className="dbg-meta">
      {`Passed: ${sum.pass} (structural only: ${sum.structuralOnly}) | Failed: ${sum.fail} | Errors: ${sum.error} | `
        + `Unverified: ${sum.unverified} | Skipped: ${sum.skip} | Unsupported: ${sum.unsupported}`}
    </div>
  );
}

export function ResultList({ results }: { results: DiagResult[] }) {
  return (
    <div className="dt-results">
      <div className="dt-banner" role="note">{BANNER}</div>
      <SummaryLine results={results} />
      {STATUS_ORDER.map(status => {
        const rows = results.filter(result => result.status === status);
        if (rows.length === 0) return null;
        return (
          <div key={status} className={`dt-block dt-block-${status}`}>
            <div className="dbg-group-title">{`${SECTION_TITLES[status]} (${rows.length})`}</div>
            {rows.map((row, i) => <ResultCard key={`${row.id}|${i}`} result={row} />)}
          </div>
        );
      })}
    </div>
  );
}

export function ContextCard({ context }: { context: DiagContext }) {
  const settings = Object.keys(context.settings).sort();
  const row = (label: string, value: string) => (
    <div className="dt-ctx-row"><span className="dbg-meta">{label}</span><span>{redactText(value) || '-'}</span></div>
  );
  const line = `${context.versions.fo4ide || 'FO4IDE'} | profile ${context.mo2Profile || 'none'} | `
    + `${context.loadOrder.length} plugins | ${context.assetRootsLowToHigh.length} asset roots`;
  return (
    <details className="dt-context" aria-label="Context" open>
      <summary className="dt-context-summary">
        <span className="dbg-group-title">Environment</span> <span className="dbg-meta">{redactText(line)}</span>
      </summary>
      {row('FO4IDE', context.versions.fo4ide)}
      {row('Build commit', context.versions.commit)}
      {row('Radicle ABI', context.versions.radicleAbi)}
      {row('Game build', context.gameBuild)}
      {row('Fallout 4 data dir', context.dataDir)}
      {row('MO2 profile', context.mo2Profile)}
      <details>
        <summary>{`Load order (${context.loadOrder.length})`}</summary>
        {context.loadOrder.map((name, i) => <div key={`${i}|${name}`} className="dbg-meta">{redactText(`${i + 1}. ${name}`)}</div>)}
      </details>
      <details>
        <summary>{`Asset roots, low to high priority (${context.assetRootsLowToHigh.length})`}</summary>
        {context.assetRootsLowToHigh.map((root, i) => <div key={`${i}|${root}`} className="dbg-meta">{redactText(`${i + 1}. ${root}`)}</div>)}
      </details>
      <details>
        <summary>{`Settings (${settings.length})`}</summary>
        {settings.map(key => <div key={key} className="dbg-meta">{`${key}: ${redactSetting(key, context.settings[key])}`}</div>)}
      </details>
    </details>
  );
}

export function Inventory({ rows }: { rows: InventoryRow[] }) {
  const count = (status: InventoryRow['status']) => rows.filter(row => row.status === status).length;
  return (
    <div>
      <div className="dbg-hint">
        Coverage is partial: this lists what FO4IDE checks today, not everything Fallout 4 needs.
      </div>
      <div className="dbg-meta">
        {`Integrated: ${count('integrated')} | Available: ${count('available')} | Gap: ${count('gap')}`}
      </div>
      <table className="dt-table dt-inventory">
        <thead><tr><th>Area</th><th>Capability</th><th>Status</th><th>Tool</th><th>Note</th></tr></thead>
        <tbody>
          {rows.map((row, i) => (
            <tr key={`${i}|${row.area}|${row.capability}`}>
              <td>{row.area}</td>
              <td>{row.capability}</td>
              <td><span className={`dbg-badge dt-inv-${row.status}`}>{row.status.toUpperCase()}</span></td>
              <td>{row.toolId || '-'}</td>
              <td>{row.note}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}

type Tab = 'overview' | 'tools' | 'history' | 'inventory';
type HistorySel = { kind: 'run'; runId: string } | { kind: 'suite'; id: string } | null;

interface SuiteRun {
  id: string;
  label: string;
  at: string;
  context: DiagContext | null;
  contextWarning: string;
  records: RunRecord[];
  notRun: NotRun[];
  stopped: boolean;
}

interface SuiteLive {
  label: string;
  total: number;
  index: number;
  title: string;
  stopping: boolean;
}

const SUITE_STOPPED_NOTE = 'Suite was cancelled: the tools after the stop did not run';

export default function DebugToolsPanel({ onClose, onOpenChecks, pollMs = 1000, openTabs, mcpFeed, mcpActive }: {
  onClose: () => void; onOpenChecks?: () => void; pollMs?: number;
  openTabs?: readonly string[]; mcpFeed?: readonly McpLiveMsg[]; mcpActive?: boolean;
}) {
  const [problem, setProblem] = useState<string | null>(null);
  const hostOk = problem === '';
  const [context, setContext] = useState<DiagContext | null>(null);
  const [list, setList] = useState<ToolList | null>(null);
  const [tab, setTab] = useState<Tab>('overview');
  const [closed, setClosed] = useState<Record<string, boolean>>({});
  const [values, setValues] = useState<Record<string, string>>({});
  const [outDirs, setOutDirs] = useState<Record<string, string>>({});
  const [query, setQuery] = useState('');
  const [selectedId, setSelectedId] = useState('');
  const [includeExpensive, setIncludeExpensive] = useState(false);
  const [suites, setSuites] = useState<SuiteRun[]>([]);
  const [suiteLive, setSuiteLive] = useState<SuiteLive | null>(null);
  const [historySel, setHistorySel] = useState<HistorySel>(null);
  const [error, setError] = useState('');
  const [contextError, setContextError] = useState('');
  const [listError, setListError] = useState('');
  const [suiteStarting, setSuiteStarting] = useState(false);
  const suiteStartingRef = useRef(false);
  const [elapsed, setElapsed] = useState<{ key: string; sec: number }>({ key: '', sec: 0 });
  const suiteGate = useSuiteGate();
  const { status, history, setPolling, poll, waitFor, rememberTools } = useToolRuns({
    pollMs, currentSuiteId: suiteGate.currentId, setError,
  });
  const active = status?.active === true;
  const busy = active || suiteLive !== null || suiteStarting;
  const activeRunKey = active
    ? `run|${status?.runId ?? ''}|${status?.toolId ?? ''}`
    : suiteLive
      ? `suite|${suiteLive.index}|${suiteLive.title}`
      : '';
  const elapsedSec = activeRunKey && elapsed.key === activeRunKey ? elapsed.sec : 0;

  const refreshContext = useCallback(async (): Promise<{ context: DiagContext | null; warning: string }> => {
    try {
      const fresh = await loadContext();
      setContext(fresh);
      setContextError('');
      return { context: fresh, warning: '' };
    } catch (e) {
      const message = errorText(e);
      console.warn('Failed to refresh debug tools context; using last known context:', message);
      setContextError(message);
      return {
        context,
        warning: `Context refresh failed (${message}); using last known context`,
      };
    }
  }, [context]);

  const loadAll = useCallback(async () => {
    const [ctx, tools] = await Promise.allSettled([loadContext(), loadList()]);
    if (ctx.status === 'fulfilled') { setContext(ctx.value); setContextError(''); } else setContextError(errorText(ctx.reason));
    if (tools.status === 'fulfilled') {
      rememberTools(tools.value.groups);
      setList(tools.value);
      setListError('');
    } else setListError(errorText(tools.reason));
  }, [rememberTools]);

  useEffect(() => {
    if (!activeRunKey) return;
    const startedAt = Date.now();
    const timer = setInterval(() => {
      setElapsed({ key: activeRunKey, sec: Math.max(0, Math.floor((Date.now() - startedAt) / 1000)) });
    }, 1000);
    return () => clearInterval(timer);
  }, [activeRunKey]);

  const [probeTick, setProbeTick] = useState(0);
  useEffect(() => {
    let alive = true;
    void debugToolsProblem().then(found => {
      if (!alive) return;
      setProblem(found);
      if (found === '') void loadAll().then(() => poll());
    });
    return () => { alive = false; };
  }, [loadAll, poll, probeTick]);

  const { requestStop } = suiteGate;
  useEffect(() => requestStop, [requestStop]);

  const groups = useMemo(() => list?.groups ?? [], [list]);
  const tools = useMemo(() => groups.flatMap(group => group.tools), [groups]);
  const effectiveValues = useMemo(
    () => mergeDefaultValues(values, tools, context),
    [values, tools, context],
  );

  const valueOf = (tool: ToolInfo, name: string, sourceValues: Record<string, string> = effectiveValues) =>
    (sourceValues[`${tool.id}|${name}`] ?? '').trim();
  const outDirOf = (tool: ToolInfo) => (outDirs[tool.id] ?? '').trim();

  const blockReason = (
    tool: ToolInfo,
    sourceValues: Record<string, string> = effectiveValues,
    sourceContext: DiagContext | null = context,
  ): string => {
    if (!tool.available) return tool.unavailableReason || 'unavailable';
    const missing = tool.params.find(param => param.required && !valueOf(tool, param.name, sourceValues));
    if (missing) return `required: ${missing.label}`;
    if (tool.writes && !tool.needsOutputDir) return 'this writing tool offers no output folder';
    if (tool.needsOutputDir) {
      if (!outDirOf(tool)) return 'type an output folder';
      return outputDirProblem(outDirOf(tool), sourceContext?.dataDir ?? '');
    }
    return '';
  };

  const startTool = async (tool: ToolInfo, sourceValues: Record<string, string> = effectiveValues): Promise<string> => {
    const params: Record<string, string> = {};
    for (const param of tool.params) {
      const value = valueOf(tool, param.name, sourceValues);
      if (value) params[param.name] = value;
    }
    if (tool.needsOutputDir) params.outputDir = outDirOf(tool);
    const runId = await startRun(tool.id, params);
    setPolling(true);
    void poll();
    return runId;
  };

  const start = async (tool: ToolInfo) => {
    setError('');
    if (!context || context.loadOrder.length === 0) void refreshContext();
    try {
      await startTool(tool);
    } catch (e) {
      setError(errorText(e));
    }
  };

  const cancel = async () => {
    try {
      await cancelRun();
      await poll();
    } catch (e) {
      setError(errorText(e));
    }
  };

  const runSuite = async (label: string, groupTools: ToolInfo[]) => {
    if (busy || suiteStartingRef.current) return;
    const id = suiteGate.begin();
    if (!id) return;
    suiteStartingRef.current = true;
    setSuiteStarting(true);
    setError('');
    try {
      const refreshed = await refreshContext();
      if (suiteGate.stopped()) return;
      const freshContext = refreshed.context;
      const suiteValues = mergeDefaultValues(values, groupTools, freshContext);
      const plan = planSuite(
        groupTools,
        tool => blockReason(tool, suiteValues, freshContext),
        includeExpensive,
      );
      let index = 0;
      setSuiteLive({ label, total: plan.tools.length, index: 0, title: '', stopping: false });
      const outcome = await runQueue(plan.tools, {
        stopped: suiteGate.stopped,
        start: async tool => {
          index += 1;
          setSuiteLive(prev => prev && { ...prev, index, title: tool.title });
          return waitFor(await startTool(tool, suiteValues));
        },
      });
      setSuites(prev => [{
        id,
        label,
        at: new Date().toISOString(),
        context: freshContext,
        contextWarning: refreshed.warning,
        records: outcome.records,
        notRun: [...plan.notRun, ...outcome.notRun],
        stopped: outcome.stopped,
      }, ...prev]);
      setHistorySel({ kind: 'suite', id });
      setTab('history');
    } finally {
      suiteStartingRef.current = false;
      setSuiteStarting(false);
      setSuiteLive(null);
      suiteGate.end();
    }
  };

  const stopSuite = async () => {
    suiteGate.requestStop();
    setSuiteLive(prev => prev && { ...prev, stopping: true });
    if (active && runTool?.cancellable) await cancel();
  };

  const shown = filterGroups(groups, query);
  const filtering = query.trim() !== '';
  const selected = tools.find(tool => tool.id === selectedId) ?? null;
  const runTool = tools.find(tool => tool.id === status?.toolId);
  const latestOf = (toolId: string) => history.find(run => run.toolId === toolId) ?? null;
  const oldestFirst = [...history].reverse();

  const runInput = (run: RunRecord): DiagReportInput =>
    ({ context, results: run.results, toolId: run.toolId, error: run.error, cancelled: run.cancelled });
  const suiteInput = (suite: SuiteRun) => {
    const label = suite.contextWarning
      ? `suite ${suite.label} (context refresh failed; using last known context)`
      : `suite ${suite.label}`;
    return sessionReport(suite.context ?? context, suite.records, suite.notRun, label);
  };
  const sessionInput = () => sessionReport(context, oldestFirst, suites.flatMap(suite => suite.notRun), 'session');

  const browseOutputDir = async (tool: ToolInfo) => {
    try {
      const dir = await getArchive()?.BrowseForFolder('Choose an output folder');
      if (dir) setOutDirs(prev => ({ ...prev, [tool.id]: dir }));
    } catch (e) {
      setError(errorText(e));
    }
  };

  const renderParam = (tool: ToolInfo, param: ToolInfo['params'][number]) => {
    const key = `${tool.id}|${param.name}`;
    const set = (value: string) => setValues(prev => ({ ...prev, [key]: value }));
    const plugins = param.kind === 'plugin' ? context?.loadOrder ?? [] : [];
    const suggestions = param.kind === 'asset' ? SAMPLE_PATHS[sampleBucket(tool.id, param)] ?? [] : [];
    const listId = suggestions.length > 0 ? `dt-samples-${tool.id}-${param.name}`.replace(/[^\w-]+/g, '-') : undefined;
    return (
      <div key={param.name} className="dt-param">
        <span className="dbg-meta">{param.required ? `${param.label} *` : param.label}</span>
        {plugins.length > 0 ? (
          <select className="dbg-tier" aria-label={param.label} value={effectiveValues[key] ?? ''} onChange={e => set(e.target.value)}>
            <option value="">(choose a plugin)</option>
            {plugins.map(name => <option key={name} value={name}>{name}</option>)}
          </select>
        ) : (
          <>
            <input className="dbg-base dt-input" list={listId} aria-label={param.label} value={effectiveValues[key] ?? ''}
                   placeholder={param.kind} onChange={e => set(e.target.value)} />
            {listId && (
              <datalist id={listId}>
                {suggestions.map(sample => <option key={sample} value={sample} />)}
              </datalist>
            )}
          </>
        )}
      </div>
    );
  };

  const toolBadges = (tool: ToolInfo) => (
    <>
      {tool.readOnly && <span className="dbg-badge dt-badge-readonly">READ-ONLY</span>}
      {tool.writes && <span className="dbg-badge dt-badge-writes">WRITES</span>}
      {isDryRun(tool) && <span className="dbg-badge dt-badge-dry">DRY-RUN</span>}
      {tool.expensive && <span className="dbg-badge dt-badge-expensive">EXPENSIVE</span>}
      {!tool.available && <span className="dbg-badge dbg-error">UNAVAILABLE</span>}
    </>
  );

  const renderRun = (run: RunRecord, heading: string) => (
    <div className="dt-run-view">
      <div className="dbg-box-row">
        <span className="dbg-title">{`${heading}: ${redactText(run.title)} (run ${run.runId})`}</span>
        <VerdictBadge verdict={runVerdict(run)} />
        <span className="dbg-meta">{new Date(run.at).toLocaleTimeString()}</span>
        <ReportActions scope="report" base={`fo4ide-${run.toolId || 'diagnostics'}`} build={() => runInput(run)} onError={setError} />
      </div>
      {run.cancelled && <div className="dt-banner" role="status">{CANCELLED_NOTE}</div>}
      {run.error && <div className="dbg-warn">{redactText(run.error)}</div>}
      {run.results.length > 0 && <ResultList results={run.results} />}
    </div>
  );

  const renderTool = (tool: ToolInfo) => {
    const block = blockReason(tool);
    const out = outDirOf(tool);
    const last = latestOf(tool.id);
    return (
      <div className="dt-tool">
        <div className="dbg-box-row">
          <span className="dt-tool-title">{tool.title}</span>
          {toolBadges(tool)}
          {tool.needsOutputDir && <span className="dbg-meta">output folder required</span>}
          <button className="sidebar-action-btn" disabled={busy || block !== ''} aria-label={`Run ${tool.title}`}
                  title={busy ? 'Another run is active' : block} onClick={() => void start(tool)}>
            <Play size={12} /> Run
          </button>
        </div>
        <div className="dt-desc">{tool.description}</div>
        {tool.evidence.length > 0 && <div className="dt-desc dbg-meta">{`Evidence: ${tool.evidence.join(', ')}`}</div>}
        {tool.params.map(param => renderParam(tool, param))}
        {tool.needsOutputDir && (
          <div className="dt-param">
            <span className="dbg-meta">Output folder *</span>
            <input className="dbg-base dt-input" aria-label="Output folder" value={outDirs[tool.id] ?? ''} placeholder="dir"
                   onChange={e => setOutDirs(prev => ({ ...prev, [tool.id]: e.target.value }))} />
            {getArchive() && <button className="sidebar-action-btn" onClick={() => void browseOutputDir(tool)}>Browse...</button>}
          </div>
        )}
        {tool.needsOutputDir && out && (
          <div className="dt-dest">{redactText(`will create debugtools-<time> inside: ${out} (folder must exist)`)}</div>
        )}
        {block && <div className="dbg-hint">{`Run disabled: ${block}`}</div>}
        {last ? renderRun(last, 'Last run') : <div className="dbg-hint">Not run yet this session.</div>}
      </div>
    );
  };

  const renderTree = () => (
    <div className="dt-left" role="navigation" aria-label="Tool tree">
      <div className="dt-search">
        <Search size={13} />
        <input aria-label="Filter tools" placeholder="Filter tools" value={query} onChange={e => setQuery(e.target.value)} />
        {filtering && <button className="dbg-close" aria-label="Clear filter" onClick={() => setQuery('')}><X size={12} /></button>}
      </div>
      <div className="dt-suite-bar">
        <div className="dt-suite-controls">
          <button className="sidebar-action-btn" aria-label="Run suite all" disabled={busy || !hostOk || tools.length === 0}
                  title="Run every read-only tool one after another" onClick={() => void runSuite('all read-only tools', tools)}>
            <Play size={12} /> Run all read-only tools
          </button>
          <label className="dt-expensive-toggle">
            <input type="checkbox" checked={includeExpensive} onChange={e => setIncludeExpensive(e.target.checked)} />
            Include expensive tools
          </label>
        </div>
        <div className="dt-suite-note dbg-meta">
          Write round-trip tools run separately because each needs a chosen scratch output folder.
        </div>
      </div>
      {shown.map(group => {
        const open = filtering || closed[group.id] !== true;
        return (
          <div key={group.id} className="dbg-group">
            <div className="dt-group-head">
              <button className="dt-group-toggle" aria-expanded={open} aria-label={`Group ${group.title}`}
                      onClick={() => setClosed(prev => ({ ...prev, [group.id]: open }))}>
                {open ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
                <span className="dbg-group-title">{group.title}</span>
              </button>
              <button className="sidebar-action-btn" aria-label={`Run suite ${group.title}`} disabled={busy}
                      title="Run the read-only tools of this group one after another"
                      onClick={() => void runSuite(group.title, groups.find(entry => entry.id === group.id)?.tools ?? [])}>
                Suite
              </button>
            </div>
            {open && group.tools.map(tool => {
              const last = latestOf(tool.id);
              return (
                <button key={tool.id} className={`dt-tree-item${tool.id === selectedId ? ' selected' : ''}`}
                        aria-current={tool.id === selectedId} onClick={() => { setSelectedId(tool.id); setTab('tools'); }}>
                  <RunDot verdict={last ? runVerdict(last) : null} />
                  <span className="dt-tree-title">{tool.title}</span>
                  {toolBadges(tool)}
                </button>
              );
            })}
          </div>
        );
      })}
      {hostOk && list && tools.length === 0 && <div className="dbg-hint">The host lists no tools.</div>}
      {tools.length > 0 && shown.length === 0 && <div className="dbg-hint">No tools match the filter.</div>}
    </div>
  );

  const renderHistoryList = () => (
    <div className="dt-left" role="navigation" aria-label="Run history">
      {history.length === 0 && suites.length === 0 && <div className="dbg-hint">No runs yet this session.</div>}
      {suites.length > 0 && <div className="dbg-group-title">Suites</div>}
      {suites.map(suite => (
        <button key={suite.id} className={`dt-tree-item${historySel?.kind === 'suite' && historySel.id === suite.id ? ' selected' : ''}`}
                aria-label={`Open suite: ${suite.label}`} onClick={() => setHistorySel({ kind: 'suite', id: suite.id })}>
          <VerdictBadge verdict={aggregateVerdict(suite.records, suite.notRun)} />
          <span className="dt-tree-title">{`Suite: ${suite.label}`}</span>
        </button>
      ))}
      {history.length > 0 && <div className="dbg-group-title">Runs</div>}
      {history.map(run => (
        <button key={run.runId} className={`dt-tree-item${historySel?.kind === 'run' && historySel.runId === run.runId ? ' selected' : ''}`}
                aria-label={`Open run ${run.runId}: ${run.title}`} onClick={() => setHistorySel({ kind: 'run', runId: run.runId })}>
          <VerdictBadge verdict={runVerdict(run)} />
          <span className="dt-tree-title">{run.title}</span>
          <span className="dbg-meta">{new Date(run.at).toLocaleTimeString()}</span>
        </button>
      ))}
    </div>
  );

  const renderSuite = (suite: SuiteRun) => {
    const sum = summariseRuns(suite.records, suite.notRun);
    const v = sum.verdicts;
    return (
      <div className="dt-suite-view">
        <div className="dbg-box-row">
          <span className="dbg-title">{`Suite: ${redactText(suite.label)}`}</span>
          <VerdictBadge verdict={aggregateVerdict(suite.records, suite.notRun)} />
          <ReportActions scope="suite report" base={`fo4ide-suite-${suite.label}`} build={() => suiteInput(suite)} onError={setError} />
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
                  onClick={() => setHistorySel({ kind: 'run', runId: run.runId })}>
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
  };

  const renderHistoryView = () => {
    if (historySel?.kind === 'suite') {
      const suite = suites.find(entry => entry.id === historySel.id);
      if (suite) return renderSuite(suite);
    }
    if (historySel?.kind === 'run') {
      const run = history.find(entry => entry.runId === historySel.runId);
      if (run) return renderRun(run, 'Run');
    }
    return <div className="dbg-hint">Pick a run or a suite to reopen its result.</div>;
  };

  const renderRunBar = () => {
    const runningTitle = runTool?.title ?? status?.toolId ?? suiteLive?.title ?? 'Working';
    const progressText = active && status ? redactText(status.progress.text) : '';
    return (
      <div className="dt-runbar" aria-label="Run bar">
        <div className="dbg-run-head">
          {suiteLive ? `Suite ${suiteLive.label}: tool ${suiteLive.index} of ${suiteLive.total}` : 'Running'}: {runningTitle}
          <span className="dt-elapsed dbg-meta" aria-label="Elapsed time">{`Elapsed: ${formatElapsed(elapsedSec)}`}</span>
          <button className="sidebar-action-btn dt-run-btn" disabled={!active || runTool?.cancellable !== true} onClick={() => void cancel()}>
            <Square size={12} /> Cancel
          </button>
          {suiteLive && (
            <button className="sidebar-action-btn dt-run-btn" disabled={suiteLive.stopping} onClick={() => void stopSuite()}>Stop suite</button>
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
  };

  return (
    <div className="dt-workspace" role="region" aria-label="Debug tools">
      <div className="dbg-header">
        <span className="dbg-title-main"><Wrench size={16} /> Debug tools</span>
        <div className="dbg-actions" role="tablist">
          <button className="sidebar-action-btn" role="tab" aria-selected={tab === 'overview'} onClick={() => setTab('overview')}>Overview</button>
          <button className="sidebar-action-btn" role="tab" aria-selected={tab === 'tools'} onClick={() => setTab('tools')}>Tools</button>
          <button className="sidebar-action-btn" role="tab" aria-selected={tab === 'history'} onClick={() => setTab('history')}>
            {`Run history (${history.length})`}
          </button>
          <button className="sidebar-action-btn" role="tab" aria-selected={tab === 'inventory'} onClick={() => setTab('inventory')}>
            Capability inventory
          </button>
        </div>
        <ReportActions scope="session report" base="fo4ide-session" build={sessionInput} disabled={history.length === 0} onError={setError} />
        <div className="dbg-actions">
          {onOpenChecks && (
            <button className="sidebar-action-btn" onClick={onOpenChecks}><ListChecks size={12} /> Debug checks</button>
          )}
          <button className="sidebar-action-btn" disabled={!hostOk || busy} onClick={() => void loadAll()}>
            <RefreshCw size={12} /> Refresh
          </button>
        </div>
        <button className="dbg-close" onClick={onClose} title="Close" aria-label="Close debug tools"><X size={16} /></button>
      </div>

      {problem && (
        <div className="dbg-warn">
          {redactText(`Debug tools are not available: ${problem}`)}
          <button className="sidebar-action-btn" onClick={() => setProbeTick(tick => tick + 1)}>Retry</button>
        </div>
      )}
      {contextError && <div className="dbg-warn">{redactText(contextError)}</div>}
      {listError && <div className="dbg-warn">{redactText(listError)}</div>}
      {error && <div className="dbg-warn">{redactText(error)}</div>}

      {hostOk && context && <ContextCard context={context} />}
      {(active || suiteLive) && renderRunBar()}

      {tab === 'overview' ? (
        hostOk && <DebugOverview openTabs={openTabs} mcpFeed={mcpFeed} mcpActive={mcpActive} />
      ) : tab === 'inventory' ? (
        <div className="dt-page">{list && <Inventory rows={list.inventory} />}</div>
      ) : (
        <div className="dt-main">
          {tab === 'tools' ? renderTree() : renderHistoryList()}
          <div className="dt-centre" role="region" aria-label={tab === 'tools' ? 'Selected tool' : 'Run result'}>
            {tab === 'tools'
              ? (selected ? renderTool(selected) : <div className="dbg-hint">Pick a tool in the tree to set its parameters and run it, or use Run suite.</div>)
              : renderHistoryView()}
          </div>
        </div>
      )}
    </div>
  );
}
