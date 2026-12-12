import { useEffect, useMemo, useRef, useState } from 'react';
import { Download, FlaskConical, Play, Save, Square, Trash2, X } from 'lucide-react';
import { getBackend, getScript } from '../../core/backend';
import { errorText } from '../../core/errors';
import '../papyrus/PapyrusPanel.css';
import './ApplyScriptPanel.css';
import { EXAMPLE_SCRIPTS, loadSavedScripts, saveScripts, type ScriptEntry } from './applyScriptExamples';
import { startRun, type ExportFile, type LogLine, type RunHandle, type RunSummary, type WorkerLike } from './applyScriptRunner';
import { createScriptWorker } from './applyScriptWorkerSource';
import LuaScriptMain from './LuaScriptMain';

const LOG_LIMIT = 5000;
const LOG_FLUSH_MS = 100;
const EXAMPLE_PREFIX = 'example:';
const SAVED_PREFIX = 'saved:';

interface PluginInfo { name: string; editable: boolean }

function saveExportFile(file: ExportFile): void {
  const url = URL.createObjectURL(new Blob([file.text], { type: file.mime }));
  const link = document.createElement('a');
  link.href = url;
  link.download = file.name.replace(/[\\/:*?"<>|]+/g, '_') || 'export.txt';
  link.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export default function ApplyScriptPanel({ onClose, createWorker = createScriptWorker }: {
  onClose: () => void;
  createWorker?: () => WorkerLike;
}) {
  const backend = getBackend();
  const scriptHost = getScript();
  const [mode, setMode] = useState<'lua' | 'js'>('lua');
  const [plugins, setPlugins] = useState<PluginInfo[]>([]);
  const [selected, setSelected] = useState<string[]>([]);
  const [signature, setSignature] = useState('');
  const [code, setCode] = useState(EXAMPLE_SCRIPTS[0].code);
  const [saved, setSaved] = useState<ScriptEntry[]>(() => loadSavedScripts());
  const [choice, setChoice] = useState(EXAMPLE_PREFIX + '0');
  const [scriptName, setScriptName] = useState('My script');
  const [dryRun, setDryRun] = useState(true);
  const [maxWrites, setMaxWrites] = useState(1000);
  const [timeoutSec, setTimeoutSec] = useState(60);
  const [log, setLog] = useState<LogLine[]>([]);
  const [progress, setProgress] = useState<{ done: number; total: number } | null>(null);
  const [running, setRunning] = useState(false);
  const [summary, setSummary] = useState<RunSummary | null>(null);
  const [exports, setExports] = useState<ExportFile[]>([]);
  const [error, setError] = useState('');
  const handle = useRef<RunHandle | null>(null);
  const logBuffer = useRef<LogLine[]>([]);
  const logTimer = useRef<ReturnType<typeof setTimeout> | undefined>(undefined);

  const flushLog = () => {
    clearTimeout(logTimer.current);
    logTimer.current = undefined;
    const lines = logBuffer.current;
    if (lines.length === 0) return;
    logBuffer.current = [];
    setLog(prev => [...prev, ...lines].slice(-LOG_LIMIT));
  };

  useEffect(() => {
    if (!backend) return;
    let cancelled = false;
    void (async () => {
      try {
        const raw = JSON.parse(await backend.GetActivePlugins()) as Array<{ Name?: unknown; Editable?: unknown }>;
        const list = raw
          .filter(p => typeof p?.Name === 'string' && p.Name.length > 0)
          .map(p => ({ name: p.Name as string, editable: p.Editable === true }));
        if (!cancelled) setPlugins(list);
      } catch (e) {
        if (!cancelled) setError('Could not list plugins: ' + errorText(e));
      }
    })();
    return () => { cancelled = true; };
  }, [backend]);

  useEffect(() => () => {
    handle.current?.stop();
    clearTimeout(logTimer.current);
  }, []);

  const writable = useMemo(() => {
    const set = new Set(plugins.filter(p => p.editable).map(p => p.name.toLowerCase()));
    return (name: string) => set.has(name.toLowerCase());
  }, [plugins]);

  const pickScript = (value: string) => {
    setChoice(value);
    const entry = value.startsWith(EXAMPLE_PREFIX)
      ? EXAMPLE_SCRIPTS[Number(value.slice(EXAMPLE_PREFIX.length))]
      : saved[Number(value.slice(SAVED_PREFIX.length))];
    if (!entry) return;
    setCode(entry.code);
    setDryRun(true);
    if (value.startsWith(SAVED_PREFIX)) setScriptName(entry.name);
  };

  const persist = (next: ScriptEntry[]) => {
    setSaved(next);
    try {
      saveScripts(next);
      setError('');
    } catch (e) {
      setError('Could not store scripts in this browser: ' + errorText(e));
    }
  };

  const saveScript = () => {
    const name = scriptName.trim();
    if (!name) return;
    const next = [...saved.filter(s => s.name !== name), { name, code }];
    persist(next);
    setChoice(SAVED_PREFIX + (next.length - 1));
  };

  const deleteScript = () => {
    if (!choice.startsWith(SAVED_PREFIX)) return;
    const next = saved.filter((_, i) => i !== Number(choice.slice(SAVED_PREFIX.length)));
    persist(next);
    setChoice(EXAMPLE_PREFIX + '0');
  };

  const run = () => {
    if (!backend || running) return;
    if (selected.length === 0) { setError('Select at least one plugin to run against.'); return; }
    setError('');
    logBuffer.current = [];
    setLog([]);
    setSummary(null);
    setProgress(null);
    setExports([]);
    setRunning(true);
    const target = backend as unknown as Record<string, (...args: unknown[]) => Promise<unknown>>;
    const started = startRun(
      {
        code, plugins: selected, signature: signature.trim().toUpperCase(), dryRun,
        maxWrites,
        timeoutMs: timeoutSec * 1000,
        writable,
      },
      {
        invoke: (method, args) => target[method](...args),
        createWorker,
        onLog: line => {
          logBuffer.current.push(line);
          if (logBuffer.current.length > LOG_LIMIT) logBuffer.current.splice(0, logBuffer.current.length - LOG_LIMIT);
          logTimer.current ??= setTimeout(flushLog, LOG_FLUSH_MS);
        },
        onProgress: (done, total) => setProgress({ done, total }),
        onExport: file => setExports(prev => [...prev, file]),
      },
    );
    handle.current = started;
    void started.done.then(result => {
      if (handle.current !== started) return;
      handle.current = null;
      flushLog();
      setSummary(result);
      setRunning(false);
    });
  };

  const stop = () => handle.current?.stop();

  const summaryText = summary
    ? `${summary.status.toUpperCase()}${summary.dryRun ? ' (dry run)' : ''}: ${summary.visited} visited, `
      + (summary.dryRun ? `${summary.wouldChange} would change` : `${summary.changed} changed`)
      + `, ${summary.errors} error(s)`
      + (summary.message ? ` - ${summary.message}` : '')
      + (!summary.dryRun && summary.changed > 0 ? '. Edits are in memory; save the plugin to write them.' : '')
    : '';

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel applyscript-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><FlaskConical size={16} /> Apply Script</span>
          <div className="applyscript-tabs" role="tablist" aria-label="Script language">
            <button role="tab" className="applyscript-tab" aria-selected={mode === 'lua'} onClick={() => setMode('lua')}>Lua</button>
            <button role="tab" className="applyscript-tab" aria-selected={mode === 'js'} onClick={() => setMode('js')}>JavaScript</button>
          </div>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>
        {!backend && <div className="papyrus-warn">Backend bridge not available -- run the desktop app (not the browser dev server).</div>}
        {error && <div className="papyrus-warn">{error}</div>}
        <LuaScriptMain host={scriptHost} plugins={plugins} onError={setError} hidden={mode !== 'lua'} />
        {mode === 'js' && <div className="applyscript-body">
          <div className="applyscript-side">
            <label className="applyscript-field">Plugins
              <select multiple className="applyscript-select applyscript-plugins" aria-label="Plugins"
                value={selected} disabled={running}
                onChange={e => setSelected(Array.from(e.target.selectedOptions, o => o.value))}>
                {plugins.map(p => (
                  <option key={p.name} value={p.name}>
                    {p.name}{p.editable ? '' : ' (read-only)'}
                  </option>
                ))}
              </select>
            </label>
            <label className="applyscript-field">Record signature (blank = all)
              <input className="applyscript-input" value={signature} maxLength={4} placeholder="NPC_"
                disabled={running} onChange={e => setSignature(e.target.value)} />
            </label>
            <label className="applyscript-field">
              <span><input type="checkbox" checked={dryRun} disabled={running}
                onChange={e => setDryRun(e.target.checked)} /> Dry run (log writes, do not make them)</span>
            </label>
            <label className="applyscript-field">Write cap
              <input className="applyscript-input" type="number" min={1} value={maxWrites} disabled={running}
                onChange={e => setMaxWrites(Number(e.target.value))} />
            </label>
            <label className="applyscript-field">Timeout (seconds)
              <input className="applyscript-input" type="number" min={1} value={timeoutSec} disabled={running}
                onChange={e => setTimeoutSec(Number(e.target.value))} />
            </label>
            <div className="applyscript-note">
              Scripts run in an isolated worker with no network. They can only use the api object.
              Writes use the normal field edit path and stay in memory until you save the plugin.
            </div>
          </div>
          <div className="applyscript-main">
            <div className="applyscript-actions">
              <select className="applyscript-select" aria-label="Script" value={choice}
                onChange={e => pickScript(e.target.value)} disabled={running}>
                {EXAMPLE_SCRIPTS.map((s, i) => <option key={EXAMPLE_PREFIX + i} value={EXAMPLE_PREFIX + i}>{s.name}</option>)}
                {saved.map((s, i) => <option key={SAVED_PREFIX + i} value={SAVED_PREFIX + i}>{s.name}</option>)}
              </select>
              <input className="applyscript-input" aria-label="Script name" value={scriptName}
                onChange={e => setScriptName(e.target.value)} />
              <button className="papyrus-run" onClick={saveScript} disabled={!scriptName.trim()}><Save size={13} /> Save</button>
              <button className="papyrus-run" onClick={deleteScript} disabled={running || !choice.startsWith(SAVED_PREFIX)}>
                <Trash2 size={13} /> Delete
              </button>
            </div>
            <textarea className="applyscript-editor" aria-label="Script code" spellCheck={false}
              value={code} onChange={e => setCode(e.target.value)} disabled={running} />
            <div className="applyscript-actions">
              <button className="papyrus-run" onClick={run} disabled={running || !backend}><Play size={13} /> {dryRun ? 'Dry run' : 'Run'}</button>
              <button className="papyrus-run" onClick={stop} disabled={!running}><Square size={13} /> Stop</button>
              {running && progress && <span className="applyscript-note">Progress {progress.done}/{progress.total}</span>}
              {running && !progress && <span className="applyscript-note">Running...</span>}
            </div>
            {exports.length > 0 && (
              <div className="applyscript-actions">
                {exports.map((file, i) => (
                  <button key={i} className="papyrus-run" onClick={() => saveExportFile(file)}>
                    <Download size={13} /> Save {file.name}
                  </button>
                ))}
              </div>
            )}
            {summary && <div className="applyscript-summary" role="status">{summaryText}</div>}
            <pre className="applyscript-log" aria-label="Script log">
              {log.map((l, i) => <div key={i} className={l.level}>{l.text}</div>)}
            </pre>
          </div>
        </div>}
      </div>
    </div>
  );
}
