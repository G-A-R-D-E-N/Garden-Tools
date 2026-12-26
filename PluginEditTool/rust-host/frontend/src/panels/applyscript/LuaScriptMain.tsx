import { useEffect, useRef, useState } from 'react';
import { Play, Save, Square, Trash2 } from 'lucide-react';
import { errorText } from '../../core/errors';
import type { ScriptHost } from '../../core/hosts/script';
import apiReference from '../../tutorial/lessons/90-lua-scripting.md?raw';
import { asJson, startLuaRun, summaryLine, type LuaRunHandle, type LuaRunOptions, type LuaSummary } from './luaRunner';

const LOG_LIMIT = 5000;
const NEW_TARGET = '';

interface LibraryEntry { file: string; name: string; origin: 'bundled' | 'user'; description: string }

const STARTER = `-- Requires a source plugin: logs every record.
function Process(record)
  Log("%s  %s", record:FormID(), record:EditorID())
end
`;

const loadLibrary = async (host: ScriptHost) => asJson<LibraryEntry[]>(await host.ListScripts());
const entryKey = (entry: LibraryEntry) => entry.origin + ':' + entry.file;

type Plugins = Array<{ name: string; editable: boolean }>;

function useLuaOptions() {
  const [source, setSource] = useState('');
  const [target, setTarget] = useState(NEW_TARGET);
  const [newTarget, setNewTarget] = useState('Patch.esp');
  const [signature, setSignature] = useState('');
  const [formKeys, setFormKeys] = useState('');
  const [dryRun, setDryRun] = useState(true);
  const [save, setSave] = useState(false);
  const [maxWrites, setMaxWrites] = useState(10000);
  const [timeLimit, setTimeLimit] = useState(600);
  return {
    source, setSource, target, setTarget, newTarget, setNewTarget, signature, setSignature, formKeys, setFormKeys,
    dryRun, setDryRun, save, setSave, maxWrites, setMaxWrites, timeLimit, setTimeLimit,
  };
}

type LuaOptions = ReturnType<typeof useLuaOptions>;

function runRequest(options: LuaOptions, code: string, name: string, forceDry: boolean): LuaRunOptions {
  const { source, target, newTarget, signature, formKeys, save, maxWrites, timeLimit } = options;
  const dry = forceDry || options.dryRun;
  return {
    source: code, name: name.trim() || 'script', sourcePlugin: source,
    targetPlugin: target === NEW_TARGET ? newTarget.trim() : target,
    signatures: signature.trim() ? [signature.trim().toUpperCase()] : [],
    formKeys: formKeys.split(/[\s,;]+/).filter(Boolean),
    dryRun: dry, save: save && !dry, maxWrites, timeLimitSeconds: timeLimit,
  };
}

function useLuaLibrary(host: ScriptHost | undefined, onError: (message: string) => void, setDryRun: (dry: boolean) => void) {
  const [library, setLibrary] = useState<LibraryEntry[]>([]);
  const [choice, setChoice] = useState('');
  const [code, setCode] = useState(STARTER);
  const [scriptName, setScriptName] = useState('my-script');

  const refresh = async () => {
    if (!host) return;
    try {
      setLibrary(await loadLibrary(host));
    } catch (e) {
      onError('Could not list scripts: ' + errorText(e));
    }
  };

  useEffect(() => {
    if (!host) return;
    let cancelled = false;
    loadLibrary(host).then(
      list => { if (!cancelled) setLibrary(list); },
      (e: unknown) => { if (!cancelled) onError('Could not list scripts: ' + errorText(e)); },
    );
    return () => { cancelled = true; };
  }, [host, onError]);

  const pick = async (value: string) => {
    setChoice(value);
    const entry = library.find(e => entryKey(e) === value);
    if (!host || !entry) return;
    try {
      const read = asJson<{ text: string }>(await host.ReadScript(entry.file, entry.origin));
      setCode(read.text);
      setDryRun(true);
      if (entry.origin === 'user') setScriptName(entry.name);
    } catch (e) {
      onError('Could not read the script: ' + errorText(e));
    }
  };

  const saveScript = async () => {
    const name = scriptName.trim();
    if (!host || !name) return;
    try {
      const saved = asJson<Partial<LibraryEntry>>(await host.SaveScript(name, code));
      onError('');
      await refresh();
      setChoice(saved.file ? 'user:' + saved.file : '');
    } catch (e) {
      onError('Could not save the script: ' + errorText(e));
    }
  };

  const deleteScript = async () => {
    const entry = library.find(e => entryKey(e) === choice);
    if (!host || !entry || entry.origin !== 'user') return;
    try {
      await host.DeleteScript(entry.file, entry.origin);
      setChoice('');
      await refresh();
    } catch (e) {
      onError('Could not delete the script: ' + errorText(e));
    }
  };

  return { library, choice, code, setCode, scriptName, setScriptName, pick, saveScript, deleteScript };
}

function useLuaRun(host: ScriptHost | undefined, onError: (message: string) => void, pollMs: number) {
  const [log, setLog] = useState<string[]>([]);
  const [progress, setProgress] = useState<{ done: number; total: number } | null>(null);
  const [running, setRunning] = useState(false);
  const [summary, setSummary] = useState<LuaSummary | null>(null);
  const handle = useRef<LuaRunHandle | null>(null);
  useEffect(() => () => handle.current?.stop(), []);

  const run = (request: LuaRunOptions) => {
    if (!host || running) return;
    onError('');
    setLog([]);
    setSummary(null);
    setProgress(null);
    setRunning(true);
    const started = startLuaRun(host, request, {
      onLog: lines => setLog(prev => [...prev, ...lines].slice(-LOG_LIMIT)),
      onProgress: (done, total) => setProgress({ done, total }),
    }, pollMs);
    handle.current = started;
    void started.done.then(result => {
      if (handle.current !== started) return;
      handle.current = null;
      setSummary(result);
      setRunning(false);
    });
  };
  const stop = () => handle.current?.stop();

  return { log, progress, running, summary, run, stop };
}

function LuaOptionsSide({ options, plugins, running }: { options: LuaOptions; plugins: Plugins; running: boolean }) {
  return (
    <div className="applyscript-side">
      <label className="applyscript-field">Source plugin (Process runs on its records)
        <select className="applyscript-select" aria-label="Source plugin" value={options.source} disabled={running}
          onChange={e => options.setSource(e.target.value)}>
          <option value="">(none)</option>
          {plugins.map(p => <option key={p.name} value={p.name}>{p.name}</option>)}
        </select>
      </label>
      <label className="applyscript-field">Record signature (blank = all)
        <input className="applyscript-input" aria-label="Signature" value={options.signature} maxLength={4} placeholder="WEAP"
          disabled={running} onChange={e => options.setSignature(e.target.value)} />
      </label>
      <label className="applyscript-field">Record FormKeys (optional, only these are processed)
        <input className="applyscript-input" aria-label="FormKeys" value={options.formKeys} placeholder="000800:Mod.esp"
          disabled={running} onChange={e => options.setFormKeys(e.target.value)} />
      </label>
      <label className="applyscript-field">Target plugin (receives the writes)
        <select className="applyscript-select" aria-label="Target plugin" value={options.target} disabled={running}
          onChange={e => options.setTarget(e.target.value)}>
          <option value={NEW_TARGET}>New or named plugin</option>
          {plugins.filter(p => p.editable).map(p => <option key={p.name} value={p.name}>{p.name}</option>)}
        </select>
      </label>
      {options.target === NEW_TARGET && (
        <input className="applyscript-input" aria-label="New target plugin" value={options.newTarget} disabled={running}
          onChange={e => options.setNewTarget(e.target.value)} />
      )}
      <label className="applyscript-field">
        <span><input type="checkbox" aria-label="Dry run" checked={options.dryRun} disabled={running}
          onChange={e => options.setDryRun(e.target.checked)} /> Dry run (log writes, do not make them)</span>
      </label>
      <label className="applyscript-field">
        <span><input type="checkbox" aria-label="Save after run" checked={options.save} disabled={running}
          onChange={e => options.setSave(e.target.checked)} /> Save the target plugin after a completed run (.bak first)</span>
      </label>
      <label className="applyscript-field">Write cap
        <input className="applyscript-input" type="number" min={1} value={options.maxWrites} disabled={running}
          onChange={e => options.setMaxWrites(Number(e.target.value))} />
      </label>
      <label className="applyscript-field">Time limit (seconds)
        <input className="applyscript-input" type="number" min={1} value={options.timeLimit} disabled={running}
          onChange={e => options.setTimeLimit(Number(e.target.value))} />
      </label>
      <div className="applyscript-note">
        Lua scripts run inside the app with no file, OS or network access. They write only to the target plugin.
        Your own scripts are kept in the scripts folder next to your settings.
      </div>
    </div>
  );
}

function LuaLibraryBar({ host, scripts, running }: {
  host: ScriptHost | undefined; scripts: ReturnType<typeof useLuaLibrary>; running: boolean;
}) {
  const chosen = scripts.library.find(e => entryKey(e) === scripts.choice);
  return (
    <div className="applyscript-actions">
      <select className="applyscript-select" aria-label="Script library" value={scripts.choice} disabled={running}
        onChange={e => { void scripts.pick(e.target.value); }}>
        <option value="">Scripts library...</option>
        {scripts.library.map(s => (
          <option key={entryKey(s)} value={entryKey(s)}>
            {s.name}{s.origin === 'bundled' ? ' (example)' : ''}{s.description ? ' - ' + s.description : ''}
          </option>
        ))}
      </select>
      <input className="applyscript-input" aria-label="Lua script name" value={scripts.scriptName}
        onChange={e => scripts.setScriptName(e.target.value)} />
      <button className="papyrus-run" onClick={() => { void scripts.saveScript(); }} disabled={!host || !scripts.scriptName.trim()}>
        <Save size={13} /> Save
      </button>
      <button className="papyrus-run" onClick={() => { void scripts.deleteScript(); }}
        disabled={running || chosen?.origin !== 'user'}>
        <Trash2 size={13} /> Delete
      </button>
    </div>
  );
}

export default function LuaScriptMain({ host, plugins, onError, pollMs = 250, hidden = false }: {
  host: ScriptHost | undefined;
  plugins: Plugins;
  onError: (message: string) => void;
  pollMs?: number;
  hidden?: boolean;
}) {
  const options = useLuaOptions();
  const scripts = useLuaLibrary(host, onError, options.setDryRun);
  const { log, progress, running, summary, run, stop } = useLuaRun(host, onError, pollMs);
  const start = (forceDry: boolean) => run(runRequest(options, scripts.code, scripts.scriptName, forceDry));
  const known = progress && progress.total > 0 ? progress : null;

  return (
    <div className="applyscript-body" hidden={hidden} style={hidden ? { display: 'none' } : undefined}>
      <LuaOptionsSide options={options} plugins={plugins} running={running} />
      <div className="applyscript-main">
        <LuaLibraryBar host={host} scripts={scripts} running={running} />
        <textarea className="applyscript-editor" aria-label="Lua code" spellCheck={false}
          value={scripts.code} onChange={e => scripts.setCode(e.target.value)} disabled={running} />
        <div className="applyscript-actions">
          <button className="papyrus-run" onClick={() => start(true)} disabled={running || !host}>
            <Play size={13} /> Dry run
          </button>
          <button className="papyrus-run" onClick={() => start(false)} disabled={running || !host || options.dryRun}>
            <Play size={13} /> Run
          </button>
          <button className="papyrus-run" onClick={stop} disabled={!running}>
            <Square size={13} /> Stop
          </button>
          {running && known && <span className="applyscript-note">Progress {known.done}/{known.total}</span>}
          {running && !known && <span className="applyscript-note">Running...</span>}
        </div>
        <details className="applyscript-reference">
          <summary>Lua API reference</summary>
          <pre aria-label="Lua API reference">{apiReference}</pre>
        </details>
        {summary && <div className="applyscript-summary" role="status">{summaryLine(summary)}</div>}
        <pre className="applyscript-log" aria-label="Lua log">
          {log.map((line, i) => <div key={i} className={line.startsWith('[dry run]') ? 'dry' : ''}>{line}</div>)}
        </pre>
      </div>
    </div>
  );
}
