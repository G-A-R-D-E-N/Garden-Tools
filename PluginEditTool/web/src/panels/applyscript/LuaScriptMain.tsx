import { useEffect, useRef, useState } from 'react';
import { Play, Save, Square, Trash2 } from 'lucide-react';
import { errorText } from '../../core/errors';
import type { ScriptHost } from '../../core/hosts/script';
import apiReference from '../../tutorial/lessons/90-lua-scripting.md?raw';
import { asJson, startLuaRun, summaryLine, type LuaRunHandle, type LuaSummary } from './luaRunner';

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

export default function LuaScriptMain({ host, plugins, onError, pollMs = 250, hidden = false }: {
  host: ScriptHost | undefined;
  plugins: Array<{ name: string; editable: boolean }>;
  onError: (message: string) => void;
  pollMs?: number;
  hidden?: boolean;
}) {
  const [library, setLibrary] = useState<LibraryEntry[]>([]);
  const [choice, setChoice] = useState('');
  const [code, setCode] = useState(STARTER);
  const [scriptName, setScriptName] = useState('my-script');
  const [source, setSource] = useState('');
  const [target, setTarget] = useState(NEW_TARGET);
  const [newTarget, setNewTarget] = useState('Patch.esp');
  const [signature, setSignature] = useState('');
  const [formKeys, setFormKeys] = useState('');
  const [dryRun, setDryRun] = useState(true);
  const [save, setSave] = useState(false);
  const [maxWrites, setMaxWrites] = useState(10000);
  const [timeLimit, setTimeLimit] = useState(600);
  const [log, setLog] = useState<string[]>([]);
  const [progress, setProgress] = useState<{ done: number; total: number } | null>(null);
  const [running, setRunning] = useState(false);
  const [summary, setSummary] = useState<LuaSummary | null>(null);
  const handle = useRef<LuaRunHandle | null>(null);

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
  useEffect(() => () => handle.current?.stop(), []);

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

  const run = (forceDry: boolean) => {
    if (!host || running) return;
    const targetPlugin = target === NEW_TARGET ? newTarget.trim() : target;
    onError('');
    setLog([]);
    setSummary(null);
    setProgress(null);
    setRunning(true);
    const dry = forceDry || dryRun;
    const started = startLuaRun(host, {
      source: code, name: scriptName.trim() || 'script', sourcePlugin: source, targetPlugin,
      signatures: signature.trim() ? [signature.trim().toUpperCase()] : [],
      formKeys: formKeys.split(/[\s,;]+/).filter(Boolean),
      dryRun: dry, save: save && !dry, maxWrites, timeLimitSeconds: timeLimit,
    }, {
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

  const libraryChoice = library.find(e => entryKey(e) === choice);
  return (
    <div className="applyscript-body" hidden={hidden} style={hidden ? { display: 'none' } : undefined}>
      <div className="applyscript-side">
        <label className="applyscript-field">Source plugin (Process runs on its records)
          <select className="applyscript-select" aria-label="Source plugin" value={source} disabled={running}
            onChange={e => setSource(e.target.value)}>
            <option value="">(none)</option>
            {plugins.map(p => <option key={p.name} value={p.name}>{p.name}</option>)}
          </select>
        </label>
        <label className="applyscript-field">Record signature (blank = all)
          <input className="applyscript-input" aria-label="Signature" value={signature} maxLength={4} placeholder="WEAP"
            disabled={running} onChange={e => setSignature(e.target.value)} />
        </label>
        <label className="applyscript-field">Record FormKeys (optional, only these are processed)
          <input className="applyscript-input" aria-label="FormKeys" value={formKeys} placeholder="000800:Mod.esp"
            disabled={running} onChange={e => setFormKeys(e.target.value)} />
        </label>
        <label className="applyscript-field">Target plugin (receives the writes)
          <select className="applyscript-select" aria-label="Target plugin" value={target} disabled={running}
            onChange={e => setTarget(e.target.value)}>
            <option value={NEW_TARGET}>New or named plugin</option>
            {plugins.filter(p => p.editable).map(p => <option key={p.name} value={p.name}>{p.name}</option>)}
          </select>
        </label>
        {target === NEW_TARGET && (
          <input className="applyscript-input" aria-label="New target plugin" value={newTarget} disabled={running}
            onChange={e => setNewTarget(e.target.value)} />
        )}
        <label className="applyscript-field">
          <span><input type="checkbox" aria-label="Dry run" checked={dryRun} disabled={running}
            onChange={e => setDryRun(e.target.checked)} /> Dry run (log writes, do not make them)</span>
        </label>
        <label className="applyscript-field">
          <span><input type="checkbox" aria-label="Save after run" checked={save} disabled={running}
            onChange={e => setSave(e.target.checked)} /> Save the target plugin after a completed run (.bak first)</span>
        </label>
        <label className="applyscript-field">Write cap
          <input className="applyscript-input" type="number" min={1} value={maxWrites} disabled={running}
            onChange={e => setMaxWrites(Number(e.target.value))} />
        </label>
        <label className="applyscript-field">Time limit (seconds)
          <input className="applyscript-input" type="number" min={1} value={timeLimit} disabled={running}
            onChange={e => setTimeLimit(Number(e.target.value))} />
        </label>
        <div className="applyscript-note">
          Lua scripts run inside the app with no file, OS or network access. They write only to the target plugin.
          Your own scripts are kept in the scripts folder next to your settings.
        </div>
      </div>
      <div className="applyscript-main">
        <div className="applyscript-actions">
          <select className="applyscript-select" aria-label="Script library" value={choice} disabled={running}
            onChange={e => { void pick(e.target.value); }}>
            <option value="">Scripts library...</option>
            {library.map(s => (
              <option key={entryKey(s)} value={entryKey(s)}>
                {s.name}{s.origin === 'bundled' ? ' (example)' : ''}{s.description ? ' - ' + s.description : ''}
              </option>
            ))}
          </select>
          <input className="applyscript-input" aria-label="Lua script name" value={scriptName}
            onChange={e => setScriptName(e.target.value)} />
          <button className="papyrus-run" onClick={() => { void saveScript(); }} disabled={!host || !scriptName.trim()}>
            <Save size={13} /> Save
          </button>
          <button className="papyrus-run" onClick={() => { void deleteScript(); }}
            disabled={running || libraryChoice?.origin !== 'user'}>
            <Trash2 size={13} /> Delete
          </button>
        </div>
        <textarea className="applyscript-editor" aria-label="Lua code" spellCheck={false}
          value={code} onChange={e => setCode(e.target.value)} disabled={running} />
        <div className="applyscript-actions">
          <button className="papyrus-run" onClick={() => run(true)} disabled={running || !host}>
            <Play size={13} /> Dry run
          </button>
          <button className="papyrus-run" onClick={() => run(false)} disabled={running || !host || dryRun}>
            <Play size={13} /> Run
          </button>
          <button className="papyrus-run" onClick={() => handle.current?.stop()} disabled={!running}>
            <Square size={13} /> Stop
          </button>
          {running && progress && progress.total > 0 && <span className="applyscript-note">Progress {progress.done}/{progress.total}</span>}
          {running && !(progress && progress.total > 0) && <span className="applyscript-note">Running...</span>}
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
