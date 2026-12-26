import { useEffect, useMemo, useRef, useState, type ChangeEvent } from 'react';
import { Tag, X, AlertTriangle } from 'lucide-react';
import { getAppInterop, getPluginInnr } from '../../core/backend';
import { errorText } from '../../core/errors';
import { innrExportFileName, parseInnrExport, parseInnrReply, previewKey, type InnrReply } from './innrModel';
import '../papyrus/PapyrusPanel.css';
import './InnrPanel.css';

interface Shown {
  title: string;
  reply: InnrReply;
  raw: string;
}

function previewedOk(previewed: string, key: string, shown: Shown | null): boolean {
  return previewed === key && shown?.reply.dryRun === true && shown.reply.count > 0;
}

async function exportInnrFile(
  host: NonNullable<ReturnType<typeof getPluginInnr>>,
  selected: string[],
): Promise<Shown> {
  const doc = parseInnrExport(await host.ExportInnr(selected.join(',')));
  const url = URL.createObjectURL(new Blob([doc.text], { type: 'application/json' }));
  const link = document.createElement('a');
  link.href = url;
  link.download = innrExportFileName(selected);
  link.click();
  URL.revokeObjectURL(url);
  const lines = [`Exported ${doc.records} INNR record(s).`, ...doc.skipped.map(line => `  ${line}`)];
  return { title: 'Export', reply: parseInnrReply(lines.join('\n')), raw: lines.join('\n') };
}

function useInnrRun() {
  const [shown, setShown] = useState<Shown | null>(null);
  const [previewed, setPreviewed] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');

  const run = async (title: string, work: () => Promise<string>, key: string, apply: boolean) => {
    setBusy(true);
    setError('');
    try {
      const raw = await work();
      const reply = parseInnrReply(raw);
      setShown({ title, reply, raw });
      setPreviewed(apply ? '' : key);
    } catch (e) {
      setPreviewed('');
      setError(`${title} failed: ${errorText(e)}`);
    } finally {
      setBusy(false);
    }
  };

  const exportJson = async (host: NonNullable<ReturnType<typeof getPluginInnr>>, selected: string[]) => {
    setBusy(true);
    setError('');
    try {
      setShown(await exportInnrFile(host, selected));
    } catch (e) {
      setError(`Export failed: ${errorText(e)}`);
    } finally {
      setBusy(false);
    }
  };

  return { shown, previewed, setPreviewed, busy, error, setError, run, exportJson };
}

function usePluginKeys(appInterop: ReturnType<typeof getAppInterop>, onError: (error: string) => void) {
  const [plugins, setPlugins] = useState<string[]>([]);
  useEffect(() => {
    if (!appInterop) return;
    appInterop.GetPlugins()
      .then(raw => setPlugins((JSON.parse(raw) as { Key: string }[]).map(row => row.Key)))
      .catch(e => { setPlugins([]); onError('Could not list plugins: ' + errorText(e)); });
  }, [appInterop, onError]);
  return plugins;
}

function PluginSection({ plugins, selected, patch, locked, onToggle, onPatch }: {
  plugins: string[];
  selected: string[];
  patch: string;
  locked: boolean;
  onToggle: (name: string) => void;
  onPatch: (name: string) => void;
}) {
  const patchOptions = plugins.filter(name => !selected.includes(name));
  return (
    <section className="innr-section">
      <h3>Plugins</h3>
      <p className="innr-hint">Tick the plugins that override instance naming rules, then pick the patch to write into.</p>
      <div className="innr-plugins" role="group" aria-label="Source plugins">
        {plugins.length === 0 && <span className="innr-hint">No plugins loaded.</span>}
        {plugins.map(name => (
          <label key={name}>
            <input type="checkbox" checked={selected.includes(name)} disabled={locked}
                   onChange={() => onToggle(name)} />
            {name}
          </label>
        ))}
      </div>
      <select aria-label="Patch plugin" value={patch} onChange={e => onPatch(e.target.value)}
              disabled={locked}>
        <option value="">Choose the patch plugin…</option>
        {patchOptions.map(name => <option key={name} value={name}>{name}</option>)}
      </select>
    </section>
  );
}

function JsonSection({ locked, importName, canExport, canPreview, canImport, onExport, onImport, onFile }: {
  locked: boolean;
  importName: string;
  canExport: boolean;
  canPreview: boolean;
  canImport: boolean;
  onExport: () => void;
  onImport: (apply: boolean) => void;
  onFile: (text: string, name: string) => void;
}) {
  const fileRef = useRef<HTMLInputElement>(null);

  const fileChosen = async (e: ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    e.target.value = '';
    if (!file) return;
    onFile(await file.text(), file.name);
  };

  return (
    <section className="innr-section">
      <h3>JSON</h3>
      <div className="innr-actions">
        <button onClick={onExport} disabled={locked || !canExport}>Export JSON</button>
        <button onClick={() => fileRef.current?.click()} disabled={locked}>Choose JSON file…</button>
        <input ref={fileRef} type="file" accept=".json,application/json" aria-label="Import file" hidden onChange={fileChosen} />
        {importName && <span className="innr-hint">{importName}</span>}
        <button onClick={() => onImport(false)} disabled={locked || !canPreview}>Preview import</button>
        <button onClick={() => onImport(true)} disabled={locked || !canImport}>Import into patch</button>
      </div>
    </section>
  );
}

export default function InnrPanel({ onClose }: { onClose: () => void }) {
  const [selected, setSelected] = useState<string[]>([]);
  const [patch, setPatch] = useState('');
  const [importText, setImportText] = useState('');
  const [importName, setImportName] = useState('');
  const { shown, previewed, setPreviewed, busy, error, setError, run, exportJson } = useInnrRun();

  const host = getPluginInnr();
  const appInterop = getAppInterop();
  const unavailable = !host;
  const locked = unavailable || busy;
  const plugins = usePluginKeys(appInterop, setError);

  const mergeKey = useMemo(() => previewKey('merge', selected, patch), [selected, patch]);
  const importKey = useMemo(() => previewKey('import', [], patch, importText), [patch, importText]);
  const mergeReady = selected.length >= 2 && patch !== '' && !selected.includes(patch);

  const toggle = (name: string) => {
    setSelected(current => current.includes(name) ? current.filter(n => n !== name) : [...current, name]);
  };
  const merge = (apply: boolean) => {
    if (!host) return;
    void run(apply ? 'Merge' : 'Merge preview', () => host.MergeInnr(selected.join(','), patch, apply), mergeKey, apply);
  };

  const importJson = (apply: boolean) => {
    if (!host) return;
    void run(apply ? 'Import' : 'Import preview', () => host.ImportInnr(importText, patch, apply), importKey, apply);
  };

  const chooseFile = (text: string, name: string) => {
    setImportText(text);
    setImportName(name);
    setPreviewed('');
  };

  const mergePreviewed = previewedOk(previewed, mergeKey, shown);
  const importPreviewed = previewedOk(previewed, importKey, shown);

  return (
    <div className="innr-workspace">
      <div className="papyrus-header">
        <span className="papyrus-title"><Tag size={16} /> Item Naming</span>
        <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
      </div>

      {unavailable && <div className="papyrus-warn">Plugin bridge not available -- run the desktop app (not the browser dev server).</div>}

      <div className="innr-body">
        {error && (
          <div className="papyrus-banner error">
            <AlertTriangle size={15} />
            <span className="papyrus-banner-text">{error}</span>
          </div>
        )}

        <PluginSection
          plugins={plugins}
          selected={selected}
          patch={patch}
          locked={locked}
          onToggle={toggle}
          onPatch={name => { setPatch(name); setPreviewed(''); }}
        />

        <section className="innr-section">
          <h3>Merge</h3>
          <p className="innr-hint">Keeps every rule from every plugin; a later plugin wins when two plugins change the same rule.</p>
          <div className="innr-actions">
            <button onClick={() => merge(false)} disabled={locked || !mergeReady}>Preview merge</button>
            <button onClick={() => merge(true)} disabled={locked || !mergePreviewed}>Merge into patch</button>
          </div>
        </section>

        <JsonSection
          locked={locked}
          importName={importName}
          canExport={selected.length > 0}
          canPreview={importText !== '' && patch !== ''}
          canImport={importPreviewed}
          onExport={() => { if (host) void exportJson(host, selected); }}
          onImport={importJson}
          onFile={chooseFile}
        />

        {shown && (
          <section className="innr-section" aria-label="Result">
            <h3>{shown.title}</h3>
            <pre className="innr-report">{shown.raw}</pre>
          </section>
        )}
      </div>
    </div>
  );
}
