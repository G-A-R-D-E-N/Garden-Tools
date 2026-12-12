import { useEffect, useState } from 'react';
import { GitCompare, X } from 'lucide-react';
import { getMasters, getPluginOps, type BatchRemapResult } from '../../core/backend';
import { errorText } from '../../core/errors';
import '../papyrus/PapyrusPanel.css';
import './ModGroupsPanel.css';

const REMAP_CAP = 300;

export default function PatchToolsPanel({ onClose }: { onClose?: () => void }) {
  const host = getPluginOps();
  const masters = getMasters();
  const [plugins, setPlugins] = useState<string[]>([]);
  const [older, setOlder] = useState('');
  const [newer, setNewer] = useState('');
  const [deltaPatch, setDeltaPatch] = useState('');
  const [deltaResult, setDeltaResult] = useState('');
  const [list, setList] = useState('');
  const [remapPatch, setRemapPatch] = useState('');
  const [remap, setRemap] = useState<BatchRemapResult | null>(null);
  const [remapError, setRemapError] = useState('');
  const [busy, setBusy] = useState(false);
  const [pluginsError, setPluginsError] = useState('');

  useEffect(() => {
    if (!masters) return;
    masters.GetPlugins()
      .then(raw => { setPlugins(JSON.parse(raw) as string[]); setPluginsError(''); })
      .catch((e: unknown) => { setPlugins([]); setPluginsError(`Could not load the plugin list: ${errorText(e)}`); });
  }, [masters]);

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

  const pluginInput = (id: string, value: string, set: (v: string) => void) => (
    <input id={id} className="patchtools-input" list="patchtools-plugins" value={value}
           onChange={e => set(e.target.value)} />
  );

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

          <section className="patchtools-section">
            <h3>Create delta patch</h3>
            <p className="modgroups-note">
              Keeps only what the newer plugin changed against the older one, and marks records only in the older plugin as deleted.
              Both need the same masters. The patch must be a loaded plugin with no records.
            </p>
            <div className="patchtools-row"><label htmlFor="delta-older">Older plugin</label>{pluginInput('delta-older', older, setOlder)}</div>
            <div className="patchtools-row"><label htmlFor="delta-newer">Newer plugin</label>{pluginInput('delta-newer', newer, setNewer)}</div>
            <div className="patchtools-row"><label htmlFor="delta-patch">Empty patch</label>{pluginInput('delta-patch', deltaPatch, setDeltaPatch)}</div>
            <div className="patchtools-row">
              <button className="sidebar-action-btn" disabled={busy || !host || !older.trim() || !newer.trim() || !deltaPatch.trim()}
                      onClick={() => runDelta(false)}>Preview</button>
              <button className="papyrus-run" disabled={busy || !host || !older.trim() || !newer.trim() || !deltaPatch.trim()}
                      onClick={() => runDelta(true)}>Create delta patch</button>
            </div>
            {deltaResult && <div className="patchtools-result">{deltaResult}</div>}
          </section>

          <section className="patchtools-section">
            <h3>Batch change referencing records</h3>
            <p className="modgroups-note">
              One pair per line as from,to (a FormKey like 000800:Old.esm or an EditorID), or xEdit&apos;s seven-column CSV:
              Signature,OldMaster,OldFormID,OldEditorID,NewEditorID,NewMaster,NewFormID.
            </p>
            <textarea className="patchtools-list" value={list} spellCheck={false} onChange={e => setList(e.target.value)}
                      aria-label="Remap list" />
            <div className="patchtools-row"><label htmlFor="remap-patch">Patch plugin</label>{pluginInput('remap-patch', remapPatch, setRemapPatch)}</div>
            <div className="patchtools-row">
              <button className="sidebar-action-btn" disabled={busy || !host || !list.trim() || !remapPatch.trim()}
                      onClick={() => runRemap(false)}>Preview list</button>
              <button className="papyrus-run" disabled={busy || !host || !list.trim() || !remapPatch.trim()}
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
        </div>
      </div>
    </div>
  );
}
