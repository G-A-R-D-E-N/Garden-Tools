import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { Copy, RefreshCw, Search } from 'lucide-react';
import { getCell } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { McpLiveMsg } from '../../shell/RecordsWorkspace';
import { debugToolsHost, redactSetting, redactText } from './debugTools';

type Row = [key: string, value: string];
interface Section { title: string; rows: Row[] }
type Json = Record<string, unknown>;

const asObject = (value: unknown): Json => (value && typeof value === 'object' && !Array.isArray(value) ? value as Json : {});
const show = (value: unknown): string => (typeof value === 'string' ? value : JSON.stringify(value) ?? 'null');

function flatten(value: unknown, prefix = ''): Row[] {
  if (value && typeof value === 'object') {
    const entries = Array.isArray(value) ? value.map((v, i) => [String(i), v] as const) : Object.entries(value);
    if (entries.length === 0) return prefix ? [[prefix, Array.isArray(value) ? '[]' : '{}']] : [];
    return entries.flatMap(([k, v]) => flatten(v, prefix ? `${prefix}.${k}` : k));
  }
  return [[prefix || 'value', show(value)]];
}

function pick(report: Json, keys: string[]): Row[] {
  return keys.flatMap(key => (key in report ? flatten(report[key], key) : []));
}

interface UndoRow { plugin: string; undo: string; redo: string }
interface Overview { report: Json | null; error: string; undo: UndoRow[] }

async function fetchOverview(): Promise<Overview> {
  let report: Json;
  try {
    report = asObject(JSON.parse(await debugToolsHost().Report()));
  } catch (e) {
    return { report: null, error: errorText(e), undo: [] };
  }
  const pending = asObject(report.mo2).pendingPlugins;
  const plugins = Array.isArray(pending) ? pending.filter((p): p is string => typeof p === 'string') : [];
  const cell = getCell();
  const undo = await Promise.all(plugins.map(async (plugin): Promise<UndoRow> => {
    if (!cell) return { plugin, undo: 'no cell host', redo: '' };
    try {
      const h = asObject(JSON.parse(await cell.GetCellEditHistory(plugin)));
      return { plugin, undo: show(h.undoCount), redo: show(h.redoCount) };
    } catch (e) {
      return { plugin, undo: `error: ${errorText(e)}`, redo: '' };
    }
  }));
  return { report, error: '', undo };
}

interface SectionInputs {
  report: Json | null;
  reportError: string;
  openTabs: readonly string[];
  undo: UndoRow[];
  mcpFeed: readonly McpLiveMsg[];
  mcpActive: boolean;
  jsErrors: string[];
}

function buildSections({ report, reportError, openTabs, undo, mcpFeed, mcpActive, jsErrors }: SectionInputs): Section[] {
  const r = report ?? {};
  const pending = asObject(r.mo2).pendingPlugins;
  const heap = (performance as Performance & { memory?: { usedJSHeapSize: number; totalJSHeapSize: number } }).memory;
  const log = asObject(r.log);
  const mo2Error = asObject(r.mo2).error;
  const failed = reportError || (mo2Error !== undefined ? show(mo2Error) : '');
  const unknown: Row[] = failed ? [['unsavedPlugins', `unknown (${reportError ? 'the report failed' : `MO2 status failed: ${failed}`})`]] : [];
  return [
    { title: 'Build', rows: pick(r, ['versions', 'gameBuild']) },
    { title: 'Health', rows: [...pick(r, ['health']), ...(reportError ? [['report', `error: ${reportError}`] as Row] : [])] },
    { title: 'Plugins and load order', rows: pick(r, ['loadOrder']) },
    { title: 'Paths', rows: [...pick(r, ['dataDir', 'mo2Profile', 'assetRootsLowToHigh']), ...flatten(log.file, 'logFile')] },
    { title: 'Open editors', rows: [
      ...openTabs.map((tab, i): Row => [`tab.${i}`, tab]),
      ...(failed ? unknown : flatten(pending ?? [], 'unsavedPlugins')),
      ...pick(r, ['mo2']).filter(([k]) => !k.startsWith('mo2.pendingPlugins')),
    ] },
    { title: 'Unsaved and undo', rows: failed ? unknown : undo.map((u): Row => [u.plugin, u.redo ? `undo ${u.undo}, redo ${u.redo}` : u.undo]) },
    { title: 'MCP', rows: [
      ...pick(r, ['mcp']),
      ...flatten({ mcpAttaches: asObject(r.health).mcpAttaches, lastMcpAttachEpoch: asObject(r.health).lastMcpAttachEpoch }, 'server'),
      ['activeNow', String(mcpActive)],
      ...mcpFeed.slice(-20).map((m, i): Row => [`call.${i}`, `${m.IsWrite ? 'write' : 'read'} ${m.Tool} ${m.Plugin} ${m.Record} ${m.Summary}`.trim()]),
    ] },
    { title: 'Settings', rows: Object.entries(asObject(r.settings)).map(([k, v]): Row => [k, redactSetting(k, show(v))]) },
    { title: 'Process and memory', rows: [
      ...pick(r, ['process']),
      ...(heap ? [['jsHeapUsedBytes', String(heap.usedJSHeapSize)], ['jsHeapTotalBytes', String(heap.totalJSHeapSize)]] as Row[] : []),
    ] },
    { title: 'Recent log', rows: [
      ...flatten(log.error ?? [], 'log.error').filter(([, v]) => v !== '[]'),
      ...(Array.isArray(log.lines) ? log.lines : []).map((line, i): Row => [`log.${i}`, show(line)]),
      ...jsErrors.map((line, i): Row => [`js.${i}`, line]),
    ] },
  ];
}

export default function DebugOverview({ openTabs = [], mcpFeed = [], mcpActive = false }: {
  openTabs?: readonly string[]; mcpFeed?: readonly McpLiveMsg[]; mcpActive?: boolean;
}) {
  const [report, setReport] = useState<Json | null>(null);
  const [reportError, setReportError] = useState('');
  const [undo, setUndo] = useState<UndoRow[]>([]);
  const [jsErrors, setJsErrors] = useState<string[]>([]);
  const [query, setQuery] = useState('');
  const [copied, setCopied] = useState('');

  const latest = useRef(0);

  const load = useCallback(() => {
    const id = ++latest.current;
    void fetchOverview().then(next => {
      if (id !== latest.current) return;
      setReport(next.report);
      setReportError(next.error);
      setUndo(next.undo);
    });
  }, []);

  useEffect(() => {
    load();
    return () => { latest.current += 1; };
  }, [load]);

  useEffect(() => {
    const keep = (text: string) => setJsErrors(prev => [...prev.slice(-49), `${new Date().toISOString()} ${text}`]);
    const onError = (e: ErrorEvent) => keep(e.message || 'script error');
    const onRejection = (e: PromiseRejectionEvent) => keep(`unhandled rejection: ${errorText(e.reason)}`);
    window.addEventListener('error', onError);
    window.addEventListener('unhandledrejection', onRejection);
    return () => {
      window.removeEventListener('error', onError);
      window.removeEventListener('unhandledrejection', onRejection);
    };
  }, []);

  const sections = useMemo(
    () => buildSections({ report, reportError, openTabs, undo, mcpFeed, mcpActive, jsErrors }),
    [report, reportError, openTabs, undo, mcpFeed, mcpActive, jsErrors],
  );

  const visible = useMemo(() => {
    const needle = query.trim().toLowerCase();
    if (!needle) return sections;
    return sections
      .map(s => (s.title.toLowerCase().includes(needle) ? s
        : { ...s, rows: s.rows.filter(([k, v]) => k.toLowerCase().includes(needle) || v.toLowerCase().includes(needle)) }))
      .filter(s => s.rows.length > 0);
  }, [sections, query]);

  const copyReport = async () => {
    const text = sections.map(s => [`== ${s.title} ==`, ...(s.rows.length ? s.rows.map(([k, v]) => `${k}: ${v}`) : ['(none)'])].join('\n')).join('\n\n');
    try {
      await navigator.clipboard.writeText(redactText(text));
      setCopied('Copied the full report.');
    } catch (e) {
      setCopied(`Copy failed: ${errorText(e)}`);
    }
  };

  return (
    <div className="dt-page" role="region" aria-label="Debug overview">
      <div className="dbg-actions">
        <label className="dt-search">
          <Search size={12} />
          <input type="search" placeholder="Search the debug report" aria-label="Search the debug report" value={query} onChange={e => setQuery(e.target.value)} />
        </label>
        <button className="sidebar-action-btn" onClick={() => void copyReport()}><Copy size={12} /> Copy full report</button>
        <button className="sidebar-action-btn" onClick={load}><RefreshCw size={12} /> Refresh report</button>
        {copied && <span role="status">{copied}</span>}
      </div>
      {visible.map(s => (
        <section key={s.title} aria-label={s.title}>
          <h3>{s.title}</h3>
          {s.rows.length === 0 ? <div className="dbg-hint">Nothing to show.</div> : (
            <table className="dt-table">
              <tbody>
                {s.rows.map(([k, v], i) => <tr key={`${k}|${i}`}><th scope="row">{k}</th><td>{redactText(v)}</td></tr>)}
              </tbody>
            </table>
          )}
        </section>
      ))}
    </div>
  );
}
