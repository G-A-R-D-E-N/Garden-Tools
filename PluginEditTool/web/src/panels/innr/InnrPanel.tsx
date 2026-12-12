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

export default function InnrPanel({ onClose }: { onClose: () => void }) {
  const [plugins, setPlugins] = useState<string[]>([]);
  const [selected, setSelected] = useState<string[]>([]);
  const [patch, setPatch] = useState('');
  const [importText, setImportText] = useState('');
  const [importName, setImportName] = useState('');
  const [shown, setShown] = useState<Shown | null>(null);
  const [previewed, setPreviewed] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const fileRef = useRef<HTMLInputElement>(null);

  const host = getPluginInnr();
  const appInterop = getAppInterop();
  const unavailable = !host;

  useEffect(() => {
    if (!appInterop) return;
    appInterop.GetPlugins()
      .then(raw => setPlugins((JSON.parse(raw) as { Key: string }[]).map(row => row.Key)))
      .catch(e => { setPlugins([]); setError('Could not list plugins: ' + errorText(e)); });
  }, [appInterop]);

  const mergeKey = useMemo(() => previewKey('merge', selected, patch), [selected, patch]);
  const importKey = useMemo(() => previewKey('import', [], patch, importText), [patch, importText]);
  const mergeReady = selected.length >= 2 && patch !== '' && !selected.includes(patch);

  const toggle = (name: string) => {
    setSelected(current => current.includes(name) ? current.filter(n => n !== name) : [...current, name]);
  };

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

  const merge = (apply: boolean) => {
    if (!host) return;
    void run(apply ? 'Merge' : 'Merge preview', () => host.MergeInnr(selected.join(','), patch, apply), mergeKey, apply);
  };

  const importJson = (apply: boolean) => {
    if (!host) return;
    void run(apply ? 'Import' : 'Import preview', () => host.ImportInnr(importText, patch, apply), importKey, apply);
  };

  const exportJson = async () => {
    if (!host) return;
    setBusy(true);
    setError('');
    try {
      const doc = parseInnrExport(await host.ExportInnr(selected.join(',')));
      const url = URL.createObjectURL(new Blob([doc.text], { type: 'application/json' }));
      const link = document.createElement('a');
      link.href = url;
      link.download = innrExportFileName(selected);
      link.click();
      URL.revokeObjectURL(url);
      const lines = [`Exported ${doc.records} INNR record(s).`, ...doc.skipped.map(line => `  ${line}`)];
      setShown({ title: 'Export', reply: parseInnrReply(lines.join('\n')), raw: lines.join('\n') });
    } catch (e) {
      setError(`Export failed: ${errorText(e)}`);
    } finally {
      setBusy(false);
    }
  };

  const fileChosen = async (e: ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    e.target.value = '';
    if (!file) return;
    setImportText(await file.text());
    setImportName(file.name);
    setPreviewed('');
  };

  const mergePreviewed = previewed === mergeKey && shown?.reply.dryRun === true && shown.reply.count > 0;
  const importPreviewed = previewed === importKey && shown?.reply.dryRun === true && shown.reply.count > 0;
  const patchOptions = plugins.filter(name => !selected.includes(name));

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

        <section className="innr-section">
          <h3>Plugins</h3>
          <p className="innr-hint">Tick the plugins that override instance naming rules, then pick the patch to write into.</p>
          <div className="innr-plugins" role="group" aria-label="Source plugins">
            {plugins.length === 0 && <span className="innr-hint">No plugins loaded.</span>}
            {plugins.map(name => (
              <label key={name}>
                <input type="checkbox" checked={selected.includes(name)} disabled={unavailable || busy}
                       onChange={() => toggle(name)} />
                {name}
              </label>
            ))}
          </div>
          <select aria-label="Patch plugin" value={patch} onChange={e => { setPatch(e.target.value); setPreviewed(''); }}
                  disabled={unavailable || busy}>
            <option value="">Choose the patch plugin…</option>
            {patchOptions.map(name => <option key={name} value={name}>{name}</option>)}
          </select>
        </section>

        <section className="innr-section">
          <h3>Merge</h3>
          <p className="innr-hint">Keeps every rule from every plugin; a later plugin wins when two plugins change the same rule.</p>
          <div className="innr-actions">
            <button onClick={() => merge(false)} disabled={unavailable || busy || !mergeReady}>Preview merge</button>
            <button onClick={() => merge(true)} disabled={unavailable || busy || !mergePreviewed}>Merge into patch</button>
          </div>
        </section>

        <section className="innr-section">
          <h3>JSON</h3>
          <div className="innr-actions">
            <button onClick={() => { void exportJson(); }} disabled={unavailable || busy || selected.length === 0}>Export JSON</button>
            <button onClick={() => fileRef.current?.click()} disabled={unavailable || busy}>Choose JSON file…</button>
            <input ref={fileRef} type="file" accept=".json,application/json" aria-label="Import file" hidden onChange={fileChosen} />
            {importName && <span className="innr-hint">{importName}</span>}
            <button onClick={() => importJson(false)} disabled={unavailable || busy || importText === '' || patch === ''}>Preview import</button>
            <button onClick={() => importJson(true)} disabled={unavailable || busy || !importPreviewed}>Import into patch</button>
          </div>
        </section>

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
