import { useEffect, useMemo, useRef, useState } from 'react';
import { Download, Play, Save, Square, Trash2 } from 'lucide-react';
import { getBackend, getRecords } from '../../core/backend';
import { pendingFromStatus } from '../../core/closeGuard';
import { errorText } from '../../core/errors';
import { EXAMPLE_SCRIPTS, loadSavedScripts, saveScripts, type ScriptEntry } from './applyScriptExamples';
import { createScriptInvoke } from './applyScriptHost';
import { startRun, type ExportFile, type LogLine, type RunHandle, type RunSummary, type WorkerLike } from './applyScriptRunner';
import { createScriptWorker } from './applyScriptWorkerSource';

const LOG_LIMIT = 5000;
const LOG_FLUSH_MS = 100;
const EXAMPLE_PREFIX = 'example:';
const SAVED_PREFIX = 'saved:';

export interface PluginInfo { name: string; editable: boolean }

interface RunRequest {
  code: string;
  plugins: string[];
  signature: string;
  dryRun: boolean;
  maxWrites: number;
  timeoutSec: number;
}

function saveExportFile(file: ExportFile): void {
  const url = URL.createObjectURL(new Blob([file.text], { type: file.mime }));
  const link = document.createElement('a');
  link.href = url;
  link.download = file.name.replace(/[\\/:*?"<>|]+/g, '_') || 'export.txt';
  link.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

function summaryLine(summary: RunSummary): string {
  return `${summary.status.toUpperCase()}${summary.dryRun ? ' (dry run)' : ''}: ${summary.visited} visited, `
    + (summary.dryRun ? `${summary.wouldChange} would change` : `${summary.changed} changed`)
    + `, ${summary.errors} error(s)`
    + (summary.message ? ` - ${summary.message}` : '')
    + (!summary.dryRun && summary.changed > 0 ? '. Edits are in memory; save the plugin to write them.' : '');
}

async function unsavedRefusal(selected: string[]): Promise<string> {
  const status = await window.chrome?.webview?.hostObjects?.workspace?.ListDirtyPlugins().catch(() => null);
  const pending = pendingFromStatus(status);
  if (!pending) return 'Could not check for unsaved plugin edits, so nothing was run. A dry run still works.';
  const wanted = new Set(selected.map(name => name.toLowerCase()));
  const unsaved = pending.filter(name => wanted.has(name.toLowerCase()));
  return unsaved.length ? `${unsaved.join(', ')} has unsaved edits. Save first, or use a dry run.` : '';
}

function useScriptLibrary(onError: (message: string) => void) {
  const [code, setCode] = useState(EXAMPLE_SCRIPTS[0].code);
  const [saved, setSaved] = useState<ScriptEntry[]>(() => loadSavedScripts());
  const [choice, setChoice] = useState(EXAMPLE_PREFIX + '0');
  const [scriptName, setScriptName] = useState('My script');
  const [dryRun, setDryRun] = useState(true);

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
      onError('');
    } catch (e) {
      onError('Could not store scripts in this browser: ' + errorText(e));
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

  return { code, setCode, saved, choice, scriptName, setScriptName, dryRun, setDryRun, pickScript, saveScript, deleteScript };
}

function useScriptRun(plugins: PluginInfo[], onError: (message: string) => void, createWorker: (code: string) => WorkerLike) {
  const [log, setLog] = useState<LogLine[]>([]);
  const [progress, setProgress] = useState<{ done: number; total: number } | null>(null);
  const [running, setRunning] = useState(false);
  const [summary, setSummary] = useState<RunSummary | null>(null);
  const [exports, setExports] = useState<ExportFile[]>([]);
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

  const addLine = (line: LogLine) => {
    logBuffer.current.push(line);
    if (logBuffer.current.length > LOG_LIMIT) logBuffer.current.splice(0, logBuffer.current.length - LOG_LIMIT);
    logTimer.current ??= setTimeout(flushLog, LOG_FLUSH_MS);
  };

  const closed = useRef(false);
  const stopRequested = useRef(false);
  useEffect(() => {
    closed.current = false;
    return () => {
      closed.current = true;
      handle.current?.stop();
      clearTimeout(logTimer.current);
    };
  }, []);

  const names = useMemo(() => ({
    all: new Set(plugins.map(p => p.name.toLowerCase())),
    editable: new Set(plugins.filter(p => p.editable).map(p => p.name.toLowerCase())),
  }), [plugins]);

  const run = async (request: RunRequest) => {
    const backend = getBackend();
    if (!backend || running) return;
    if (request.plugins.length === 0) { onError('Select at least one plugin to run against.'); return; }
    onError('');
    logBuffer.current = [];
    setLog([]);
    setSummary(null);
    setProgress(null);
    setExports([]);
    setRunning(true);
    stopRequested.current = false;
    if (!request.dryRun) {
      const refusal = await unsavedRefusal(request.plugins);
      if (closed.current) return;
      if (stopRequested.current) { setRunning(false); return; }
      if (refusal) { onError(refusal); setRunning(false); return; }
    }
    const writable = (name: string) => names.editable.has(name.toLowerCase());
    const started = startRun(
      {
        code: request.code, plugins: request.plugins, signature: request.signature.trim().toUpperCase(),
        dryRun: request.dryRun, maxWrites: request.maxWrites, timeoutMs: request.timeoutSec * 1000,
        writable,
        exists: name => names.all.has(name.toLowerCase()),
      },
      {
        invoke: createScriptInvoke(backend, getRecords(), writable),
        createWorker,
        onLog: addLine,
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

  const stop = () => {
    stopRequested.current = true;
    handle.current?.stop();
  };

  return { log, progress, running, summary, exports, run, stop };
}

export default function JsScriptMain({ plugins, onError, createWorker = createScriptWorker, hidden = false }: {
  plugins: PluginInfo[];
  onError: (message: string) => void;
  createWorker?: (code: string) => WorkerLike;
  hidden?: boolean;
}) {
  const library = useScriptLibrary(onError);
  const { log, progress, running, summary, exports, run, stop } = useScriptRun(plugins, onError, createWorker);
  const [selected, setSelected] = useState<string[]>([]);
  const [signature, setSignature] = useState('');
  const [maxWrites, setMaxWrites] = useState(1000);
  const [timeoutSec, setTimeoutSec] = useState(60);
  const { code, dryRun, choice } = library;

  return (
    <div className="applyscript-body" hidden={hidden} style={hidden ? { display: 'none' } : undefined}>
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
            onChange={e => library.setDryRun(e.target.checked)} /> Dry run (log writes, do not make them)</span>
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
          Scripts run in a background worker that is not a security sandbox, so only run scripts you trust.
          The page's content security policy blocks connections to other hosts.
          Writes use the normal edit path and stay in memory until you save the plugin.
        </div>
      </div>
      <div className="applyscript-main">
        <div className="applyscript-actions">
          <select className="applyscript-select" aria-label="Script" value={choice}
            onChange={e => library.pickScript(e.target.value)} disabled={running}>
            {EXAMPLE_SCRIPTS.map((s, i) => <option key={EXAMPLE_PREFIX + i} value={EXAMPLE_PREFIX + i}>{s.name}</option>)}
            {library.saved.map((s, i) => <option key={SAVED_PREFIX + i} value={SAVED_PREFIX + i}>{s.name}</option>)}
          </select>
          <input className="applyscript-input" aria-label="Script name" value={library.scriptName}
            onChange={e => library.setScriptName(e.target.value)} />
          <button className="papyrus-run" onClick={library.saveScript} disabled={!library.scriptName.trim()}>
            <Save size={13} /> Save
          </button>
          <button className="papyrus-run" onClick={library.deleteScript} disabled={running || !choice.startsWith(SAVED_PREFIX)}>
            <Trash2 size={13} /> Delete
          </button>
        </div>
        <textarea className="applyscript-editor" aria-label="Script code" spellCheck={false}
          value={code} onChange={e => library.setCode(e.target.value)} disabled={running} />
        <div className="applyscript-actions">
          <button className="papyrus-run" disabled={running || !getBackend()}
            onClick={() => void run({ code, plugins: selected, signature, dryRun, maxWrites, timeoutSec })}>
            <Play size={13} /> {dryRun ? 'Dry run' : 'Run'}
          </button>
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
        {summary && <div className="applyscript-summary" role="status">{summaryLine(summary)}</div>}
        <pre className="applyscript-log" aria-label="Script log">
          {log.map((l, i) => <div key={i} className={l.level}>{l.text}</div>)}
        </pre>
      </div>
    </div>
  );
}
