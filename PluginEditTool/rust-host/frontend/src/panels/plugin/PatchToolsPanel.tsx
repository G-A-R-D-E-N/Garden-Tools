import { useEffect, useState } from 'react';
import { GitCompare, X } from 'lucide-react';
import { getMasters, getPluginOps, type BatchRemapResult } from '../../core/backend';
import { errorText } from '../../core/errors';
import { unavailableReason } from '../../core/unportedMethods';
import '../papyrus/PapyrusPanel.css';
import './ModGroupsPanel.css';

const REMAP_CAP = 300;

interface SectionProps {
  host: ReturnType<typeof getPluginOps>;
  busy: boolean;
  setBusy: (busy: boolean) => void;
}

function PluginInput({ id, value, onChange }: { id: string; value: string; onChange: (value: string) => void }) {
  return (
    <input id={id} className="patchtools-input" list="patchtools-plugins" value={value}
           onChange={e => onChange(e.target.value)} />
  );
}

function DeltaSection({ host, busy, setBusy }: SectionProps) {
  const [older, setOlder] = useState('');
  const [newer, setNewer] = useState('');
  const [deltaPatch, setDeltaPatch] = useState('');
  const [deltaResult, setDeltaResult] = useState('');

  const runDelta = async (apply: boolean) => {
    if (!host) return;
    setBusy(true);
    try {
      setDeltaResult(await host.CreateDeltaPatch(older.trim(), newer.trim(), deltaPatch.trim(), apply));
    } catch (e) {
      setDeltaResult(errorText(e));
    } finally {
      setBusy(false);
    }
  };

  const unavailable = unavailableReason('plugin', 'CreateDeltaPatch');
  const incomplete = !!unavailable || !host || !older.trim() || !newer.trim() || !deltaPatch.trim();
  return (
    <section className="patchtools-section">
      <h3>Create delta patch</h3>
      {unavailable && <div className="papyrus-warn">{unavailable}</div>}
      <p className="modgroups-note">
        Keeps only what the newer plugin changed against the older one, and marks records only in the older plugin as deleted.
        Both need the same masters. The patch must be a loaded plugin with no records.
      </p>
      <div className="patchtools-row"><label htmlFor="delta-older">Older plugin</label><PluginInput id="delta-older" value={older} onChange={setOlder} /></div>
      <div className="patchtools-row"><label htmlFor="delta-newer">Newer plugin</label><PluginInput id="delta-newer" value={newer} onChange={setNewer} /></div>
      <div className="patchtools-row"><label htmlFor="delta-patch">Empty patch</label><PluginInput id="delta-patch" value={deltaPatch} onChange={setDeltaPatch} /></div>
      <div className="patchtools-row">
        <button className="sidebar-action-btn" disabled={busy || incomplete}
                onClick={() => runDelta(false)}>Preview</button>
        <button className="papyrus-run" disabled={busy || incomplete}
                onClick={() => runDelta(true)}>Create delta patch</button>
      </div>
      {deltaResult && <div className="patchtools-result">{deltaResult}</div>}
    </section>
  );
}

function RemapSection({ host, busy, setBusy }: SectionProps) {
  const [list, setList] = useState('');
  const [remapPatch, setRemapPatch] = useState('');
  const [remap, setRemap] = useState<BatchRemapResult | null>(null);
  const [remapError, setRemapError] = useState('');

  const runRemap = async (apply: boolean) => {
    if (!host) return;
    setBusy(true);
    setRemapError('');
    try {
      setRemap(await host.BatchChangeReferencingRecords(list, remapPatch.trim(), apply, REMAP_CAP));
    } catch (e) {
      setRemap(null);
      setRemapError(errorText(e));
    } finally {
      setBusy(false);
    }
  };

  const unavailable = unavailableReason('plugin', 'BatchChangeReferencingRecords');
  const incomplete = !!unavailable || !host || !list.trim() || !remapPatch.trim();
  return (
    <section className="patchtools-section">
      <h3>Batch change referencing records</h3>
      {unavailable && <div className="papyrus-warn">{unavailable}</div>}
      <p className="modgroups-note">
        One pair per line as from,to (a FormKey like 000800:Old.esm or an EditorID), or xEdit&apos;s seven-column CSV:
        Signature,OldMaster,OldFormID,OldEditorID,NewEditorID,NewMaster,NewFormID.
      </p>
      <textarea className="patchtools-list" value={list} spellCheck={false} onChange={e => setList(e.target.value)}
                aria-label="Remap list" />
      <div className="patchtools-row"><label htmlFor="remap-patch">Patch plugin</label><PluginInput id="remap-patch" value={remapPatch} onChange={setRemapPatch} /></div>
      <div className="patchtools-row">
        <button className="sidebar-action-btn" disabled={busy || incomplete}
                onClick={() => runRemap(false)}>Preview list</button>
        <button className="papyrus-run" disabled={busy || incomplete}
                onClick={() => runRemap(true)}>Apply list</button>
      </div>
      {remapError && <div className="patchtools-result"><span className="err">{remapError}</span></div>}
      {remap && (
        <div className="patchtools-result">
          {remap.messages.map((m, i) => <div key={`m${i}`}>{m}</div>)}
          {remap.entries.map(row => (
            <div key={row.line} className={row.ok ? '' : 'err'}>
              Line {row.line}: {row.from} to {row.to} -- {row.ok ? row.result : row.error}
            </div>
          ))}
          <div>{remap.dryRun ? 'Preview only. ' : ''}{remap.failed} line(s) failed.</div>
        </div>
      )}
    </section>
  );
}

export default function PatchToolsPanel({ onClose }: { onClose?: () => void }) {
  const host = getPluginOps();
  const masters = getMasters();
  const [plugins, setPlugins] = useState<string[]>([]);
  const [busy, setBusy] = useState(false);
  const [pluginsError, setPluginsError] = useState('');

  useEffect(() => {
    if (!masters) return;
    masters.GetPlugins()
      .then(raw => { setPlugins(JSON.parse(raw) as string[]); setPluginsError(''); })
      .catch((e: unknown) => { setPlugins([]); setPluginsError(`Could not load the plugin list: ${errorText(e)}`); });
  }, [masters]);

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel patchtools-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><GitCompare size={16} /> Patch Tools</span>
          {onClose && <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>}
        </div>
        <div className="patchtools-body">
          {!host && <div className="papyrus-warn">Plugin bridge not available -- run the desktop app (not the browser dev server).</div>}
          {pluginsError && <div className="patchtools-result"><span className="err">{pluginsError}</span></div>}
          <datalist id="patchtools-plugins">{plugins.map(p => <option key={p} value={p} />)}</datalist>

          <DeltaSection host={host} busy={busy} setBusy={setBusy} />

          <RemapSection host={host} busy={busy} setBusy={setBusy} />
        </div>
      </div>
    </div>
  );
}
