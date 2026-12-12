import { useState, useEffect, useMemo, useRef } from 'react';
import { Link2, X, RefreshCw, ArrowUp, ArrowDown, Save, CheckCircle2, AlertTriangle, XCircle } from 'lucide-react';
import { getBackend, getMasters, getRecords, type MasterRow, type MastersListResult, type VwdFromMeshesResult } from '../../core/backend';
import { errorText } from '../../core/errors';
import { loadOrderNames, sortMastersByLoadOrder } from './mastersSort';
import '../papyrus/PapyrusPanel.css';
import './MastersPanel.css';

const LS = (k: string, d: string) => localStorage.getItem('masters.' + k) ?? d;
const setLS = (k: string, v: string) => localStorage.setItem('masters.' + k, v);
const OK_RESULT = /^(Wrote|Reordered|Saved|Removed|No unused|Set Visible|\d+ reference)/;


export default function MastersPanel({ onClose, initialPlugin, embedded = false }: {
  onClose?: () => void;
  initialPlugin?: string;
  embedded?: boolean;
}) {
  const [plugins, setPlugins] = useState<string[]>([]);
  const [plugin, setPlugin] = useState(() => initialPlugin || LS('plugin', ''));
  const activePlugin = embedded && initialPlugin ? initialPlugin : plugin;
  const [rows, setRows] = useState<MasterRow[] | null>(null);
  const [order, setOrder] = useState<string[]>([]);
  const [light, setLight] = useState(false);
  const [origLight, setOrigLight] = useState(false);
  const [esm, setEsm] = useState(false);
  const [origEsm, setOrigEsm] = useState(false);
  const [localized, setLocalized] = useState(false);
  const [origLocalized, setOrigLocalized] = useState(false);
  const [vwdPreview, setVwdPreview] = useState<VwdFromMeshesResult | null>(null);
  const [busy, setBusy] = useState(false);
  const [result, setResult] = useState('');
  const [log, setLog] = useState<string[]>([]);
  const [error, setError] = useState('');
  const [cleanPreview, setCleanPreview] = useState('');
  const [staged, setStaged] = useState(false);
  const loadSeq = useRef(0);

  const masters = getMasters();
  const unavailable = !masters;

  useEffect(() => {
    if (!embedded) setLS('plugin', plugin);
  }, [embedded, plugin]);

  useEffect(() => {
    if (!masters || embedded) return;
    masters.GetPlugins()
      .then(raw => setPlugins(JSON.parse(raw) as string[]))
      .catch(e => { setPlugins([]); setError('Could not list plugins: ' + errorText(e)); });
  }, [masters, embedded]);

  useEffect(() => {
    if (!embedded || !masters || !initialPlugin) return;
    const mySeq = ++loadSeq.current;
    let cancelled = false;
    void (async () => {
      try {
        const raw = await masters.List(initialPlugin);
        if (cancelled || loadSeq.current !== mySeq) return;
        const parsed = JSON.parse(raw) as MastersListResult;
        if (parsed.error) throw new Error(parsed.error);
        if (!parsed.masters) throw new Error('no masters');
        setRows(parsed.masters);
        setOrder(parsed.masters.map(m => m.name));
        setLight(!!parsed.light);
        setOrigLight(!!parsed.light);
        setEsm(!!parsed.master);
        setOrigEsm(!!parsed.master);
        setLocalized(!!parsed.localized);
        setOrigLocalized(!!parsed.localized);
        setVwdPreview(null);
        setCleanPreview('');
        setError('');
        setResult('');
        setStaged(false);
      } catch (e) {
        if (cancelled || loadSeq.current !== mySeq) return;
        setRows(null);
        setError('Could not load masters: ' + (e instanceof Error ? e.message : String(e)));
      }
    })();
    return () => { cancelled = true; };
  }, [embedded, masters, initialPlugin]);

  const selectPlugin = (name: string) => {
    loadSeq.current++;
    setPlugin(name);
    setRows(null);
    setOrder([]);
    setLight(false);
    setOrigLight(false);
    setEsm(false);
    setOrigEsm(false);
    setLocalized(false);
    setOrigLocalized(false);
    setVwdPreview(null);
    setCleanPreview('');
    setStaged(false);
    setResult('');
    setError('');
    setBusy(false);
  };

  const appendLog = (line: string) =>
    setLog(prev => [`[${new Date().toLocaleTimeString()}] ${line}`, ...prev].slice(0, 200));

  const load = async (p?: string, message = '') => {
    const name = (p ?? activePlugin).trim();
    if (!masters || !name) return;
    const mySeq = ++loadSeq.current;
    setBusy(true); setError(''); setResult('');
    try {
      const raw = await masters.List(name);
      if (loadSeq.current !== mySeq) return;
      const parsed = JSON.parse(raw) as MastersListResult;
      if (parsed.error) throw new Error(parsed.error);
      if (!parsed.masters) throw new Error('no masters');
      setRows(parsed.masters);
      setOrder(parsed.masters.map(m => m.name));
      setLight(!!parsed.light);
      setOrigLight(!!parsed.light);
      setEsm(!!parsed.master);
      setOrigEsm(!!parsed.master);
      setLocalized(!!parsed.localized);
      setOrigLocalized(!!parsed.localized);
      setVwdPreview(null);
      setCleanPreview('');
      setResult(message);
      appendLog(`• loaded masters of ${name} (${parsed.masters.length})`);
    } catch (e) {
      if (loadSeq.current !== mySeq) return;
      setRows(null);
      setError('Could not load masters: ' + (e instanceof Error ? e.message : String(e)));
    } finally { if (loadSeq.current === mySeq) setBusy(false); }
  };

  const orderDirty = useMemo(() => rows != null && order.some((n, i) => n !== rows[i]?.name), [order, rows]);
  const lightDirty = light !== origLight;
  const headerDirty = lightDirty || esm !== origEsm || localized !== origLocalized;

  const move = (i: number, dir: -1 | 1) => {
    const j = i + dir;
    if (j < 0 || j >= order.length) return;
    const next = order.slice();
    [next[i], next[j]] = [next[j], next[i]];
    setOrder(next);
  };

  const sortByLoadOrder = async () => {
    if (!masters) return;
    const mySeq = loadSeq.current;
    setBusy(true);
    try {
      const backend = getBackend();
      const raw = backend ? await backend.GetActivePlugins() : await masters.GetPlugins();
      if (loadSeq.current !== mySeq) return;
      const sorted = sortMastersByLoadOrder(order, loadOrderNames(raw));
      setOrder(sorted);
      appendLog('• sorted masters by load order (not written yet)');
    } catch (e) {
      appendLog('✗ sort masters failed -- ' + errorText(e));
    } finally { if (loadSeq.current === mySeq) setBusy(false); }
  };

  const applyOrder = async () => {
    if (!masters || !activePlugin.trim() || !orderDirty) return;
    const mySeq = loadSeq.current;
    setBusy(true);
    let reloading = false;
    try {
      const res = await masters.Reorder(activePlugin, JSON.stringify(order));
      const ok = /^(Reordered|Wrote) /.test(res);
      appendLog(`${ok ? '✓' : '✗'} ${ok ? 'reordered masters' : 'reorder failed'}`);
      if (loadSeq.current !== mySeq) return;
      if (ok) { setStaged(true); reloading = true; await load(activePlugin, res); }
      else setResult(res);
    } catch (e) {
      appendLog('✗ reorder failed -- ' + (e instanceof Error ? e.message : String(e)));
    } finally { if (!reloading && loadSeq.current === mySeq) setBusy(false); }
  };

  const eslEligible = async (name: string): Promise<boolean> => {
    const backend = getBackend();
    if (!backend) return true;
    try {
      const verdict = String(await backend.CheckEslEligibility(name));
      if (/already ESL-compatible/.test(verdict)) return true;
      appendLog(`✗ Not flagged as ESL: ${verdict}`);
      return false;
    } catch (e) {
      appendLog('✗ ESL eligibility check failed -- ' + errorText(e));
      return false;
    }
  };

  const toggleLight = async (checked: boolean) => {
    if (!masters || !activePlugin.trim()) return;
    const mySeq = loadSeq.current;
    setLight(checked);
    setBusy(true);
    try {
      if (checked && getBackend() && !(await eslEligible(activePlugin))) {
        if (loadSeq.current === mySeq) setLight(!checked);
        return;
      }
      const res = await masters.SetLight(activePlugin, checked);
      const ok = /^Set the ESL|^Cleared the ESL/.test(res);
      appendLog(`${ok ? '✓' : '✗'} ${res}`);
      if (!ok && loadSeq.current === mySeq) setLight(!checked);
    } catch (e) {
      if (loadSeq.current === mySeq) setLight(!checked);
      appendLog('✗ set_light_flag failed -- ' + (e instanceof Error ? e.message : String(e)));
    } finally { if (loadSeq.current === mySeq) setBusy(false); }
  };

  const toggleEsm = async (checked: boolean) => {
    if (!masters || !activePlugin.trim()) return;
    const mySeq = loadSeq.current;
    setEsm(checked);
    setBusy(true);
    setResult('');
    try {
      const res = await masters.SetMaster(activePlugin, checked);
      const ok = /^Set the ESM|^Cleared the ESM|^'[^']*' already /.test(res);
      appendLog(`${ok ? '✓' : '✗'} ${res}`);
      if (loadSeq.current !== mySeq) return;
      if (!ok) setEsm(!checked);
      if (/\.esm, so the game/.test(res)) setResult('WARNING: ' + res);
    } catch (e) {
      if (loadSeq.current === mySeq) { setEsm(!checked); setResult(errorText(e)); }
      appendLog('✗ set_master_flag failed -- ' + errorText(e));
    } finally { if (loadSeq.current === mySeq) setBusy(false); }
  };

  const toggleLocalized = async (checked: boolean) => {
    const backend = getBackend();
    if (!backend || !activePlugin.trim()) return;
    const mySeq = loadSeq.current;
    setLocalized(checked);
    setBusy(true);
    setResult('');
    try {
      const res = await backend.SetLocalizedFlag(activePlugin, checked);
      const ok = /^Set the Localized|^Cleared the Localized|^'[^']*' already /.test(res);
      appendLog(`${ok ? '✓' : '✗'} ${res}`);
      if (loadSeq.current !== mySeq) return;
      if (!ok) setLocalized(!checked);
      if (/WARNING/.test(res)) setResult(res);
    } catch (e) {
      if (loadSeq.current === mySeq) { setLocalized(!checked); setResult(errorText(e)); }
      appendLog('✗ set_localized_flag failed -- ' + errorText(e));
    } finally { if (loadSeq.current === mySeq) setBusy(false); }
  };

  const runVwd = async (apply: boolean) => {
    const records = getRecords();
    if (!records || !activePlugin.trim()) return;
    const mySeq = loadSeq.current;
    setBusy(true);
    setResult('');
    try {
      const res = JSON.parse(await records.SetVwdFromMeshes(activePlugin, apply)) as VwdFromMeshesResult;
      appendLog(`✓ ${res.message}`);
      if (loadSeq.current !== mySeq) return;
      if (apply) { setVwdPreview(null); if (res.changed > 0) setStaged(true); }
      else setVwdPreview(res);
      setResult(res.message);
    } catch (e) {
      appendLog('✗ visible-when-distant batch failed -- ' + errorText(e));
      if (loadSeq.current === mySeq) setResult(errorText(e));
    } finally { if (loadSeq.current === mySeq) setBusy(false); }
  };

  const cleanMasters = async (apply: boolean) => {
    if (!masters || !activePlugin.trim()) return;
    const mySeq = loadSeq.current;
    setBusy(true);
    let reloading = false;
    try {
      const res = await masters.CleanUnused(activePlugin, apply);
      appendLog(`${/^(DRY RUN|Removed|No unused)/.test(res) ? '✓' : '✗'} ${res}`);
      if (loadSeq.current !== mySeq) return;
      setCleanPreview(!apply && res.startsWith('DRY RUN:') ? res : '');
      if (apply && res.startsWith('Removed')) { setStaged(true); reloading = true; await load(activePlugin, res); }
      else if (!apply) setResult(res);
    } catch (e) {
      appendLog('✗ clean masters failed -- ' + (e instanceof Error ? e.message : String(e)));
    } finally { if (!reloading && loadSeq.current === mySeq) setBusy(false); }
  };

  const savePlugin = async () => {
    if (!masters || !activePlugin.trim()) return;
    const mySeq = loadSeq.current;
    setBusy(true);
    let reloading = false;
    try {
      const res = await masters.SavePlugin(activePlugin);
      const ok = /^Saved /.test(res);
      appendLog(`${ok ? '✓' : '✗'} ${ok ? 'saved ' + activePlugin : 'save failed'}`);
      if (loadSeq.current !== mySeq) return;
      if (ok) { setOrigLight(light); setOrigEsm(esm); setOrigLocalized(localized); setStaged(false); reloading = true; await load(activePlugin, res); }
      else setResult(res);
    } catch (e) {
      appendLog('✗ save failed -- ' + (e instanceof Error ? e.message : String(e)));
    } finally { if (!reloading && loadSeq.current === mySeq) setBusy(false); }
  };

  const panelBody = (
    <div className={embedded ? 'masters-embedded' : 'papyrus-modal glass-panel masters-modal'} onClick={e => e.stopPropagation()}>
      <div className="papyrus-header">
        <span className="papyrus-title"><Link2 size={16} /> {embedded ? `File Header — ${activePlugin}` : 'Masters'}</span>
        {onClose && <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>}
      </div>

      {unavailable && <div className="papyrus-warn">Masters bridge not available -- run the desktop app (not the browser dev server).</div>}

      {!embedded && (
        <div className="masters-toolbar">
          <select className="masters-plugin-select" value={plugin} onChange={e => selectPlugin(e.target.value)} disabled={unavailable}>
            <option value="">Choose a plugin…</option>
            {plugins.map(p => <option key={p} value={p}>{p}</option>)}
          </select>
          <button className="papyrus-run masters-load-btn" onClick={() => load()} disabled={busy || unavailable || !plugin.trim()}>
            <RefreshCw size={13} /> {busy ? 'Loading…' : 'Load'}
          </button>
        </div>
      )}

        <div className="masters-body">
          {!rows ? (
            <div className="nif-view-empty">{unavailable ? 'Masters bridge unavailable.' : error || 'Pick a plugin, then Load.'}</div>
          ) : (
            <>
              <table className="masters-table">
                <thead>
                  <tr><th></th><th>#</th><th>Master</th><th>Size</th><th>Used</th></tr>
                </thead>
                <tbody>
                  {order.map((name, i) => {
                    const row = rows.find(r => r.name === name);
                    return (
                      <tr key={name} className={row && !row.used ? 'unused' : ''}>
                        <td className="masters-reorder-cell">
                          <button className="masters-mini-btn" disabled={i === 0} onClick={() => move(i, -1)} title="Move up"><ArrowUp size={12} /></button>
                          <button className="masters-mini-btn" disabled={i === order.length - 1} onClick={() => move(i, 1)} title="Move down"><ArrowDown size={12} /></button>
                        </td>
                        <td>{i}</td>
                        <td className="masters-name">{name}</td>
                        <td>{row?.size != null ? `${row.size.toLocaleString()} B` : '--'}</td>
                        <td>{row?.used ? 'used' : <span className="masters-unused-flag">UNUSED</span>}</td>
                      </tr>
                    );
                  })}
                </tbody>
              </table>

              <div className="masters-flag-row">
                <label className="masters-flag-label">
                  <input type="checkbox" checked={light} disabled={busy || unavailable}
                         onChange={e => toggleLight(e.target.checked)} />
                  Light plugin (ESL)
                </label>
                <label className="masters-flag-label">
                  <input type="checkbox" checked={esm} disabled={busy || unavailable}
                         onChange={e => toggleEsm(e.target.checked)} />
                  Master (ESM)
                </label>
                <label className="masters-flag-label">
                  <input type="checkbox" checked={localized} disabled={busy || unavailable}
                         onChange={e => toggleLocalized(e.target.checked)} />
                  Localized
                </label>
                {(headerDirty || staged) && <span className="masters-dirty-badge">unsaved -- click Save Plugin</span>}
              </div>

              <div className="masters-flag-row">
                <button className="sidebar-action-btn" disabled={busy || unavailable} onClick={() => runVwd(false)}
                        title="Find exterior references whose base object has a distant LOD mesh and is not yet Visible when distant">
                  Find VWD references
                </button>
                {vwdPreview && vwdPreview.candidates > 0 && (
                  <button className="sidebar-action-btn" disabled={busy || unavailable} onClick={() => runVwd(true)}>
                    Set VWD on {vwdPreview.candidates}
                  </button>
                )}
              </div>

              <div className="masters-actions">
                <button className="sidebar-action-btn" disabled={busy || order.length < 2} onClick={sortByLoadOrder}
                        title="Order the masters by the current load order, then Apply New Order">
                  Sort masters
                </button>
                <button className="sidebar-action-btn" disabled={!orderDirty || busy} onClick={applyOrder}>
                  Apply New Order
                </button>
                <button className="sidebar-action-btn" disabled={busy || orderDirty} onClick={() => cleanMasters(false)}
                        title="Preview which unreferenced masters would be removed">
                  Clean Masters
                </button>
                {cleanPreview && (
                  <button className="sidebar-action-btn" disabled={busy} onClick={() => cleanMasters(true)}>
                    Remove them
                  </button>
                )}
                <button className="papyrus-run" disabled={!(headerDirty || staged) || busy} onClick={savePlugin}>
                  <Save size={14} /> Save Plugin
                </button>
              </div>
            </>
          )}

          {result && (
            <div className={`papyrus-banner ${OK_RESULT.test(result) ? 'ok' : /WARNING|DRY RUN/.test(result) ? 'warn' : 'error'}`}>
              {OK_RESULT.test(result) ? <CheckCircle2 size={15} /> : /WARNING|DRY RUN/.test(result) ? <AlertTriangle size={15} /> : <XCircle size={15} />}
              <span className="papyrus-banner-text">{result}</span>
            </div>
          )}

          <div className="papyrus-log-head">
            <span>LOG ({log.length})</span>
            {log.length > 0 && <button className="papyrus-copy" onClick={() => setLog([])}>Clear</button>}
          </div>
          <div className="papyrus-log-body">
            {log.length === 0 ? <div className="papyrus-log-empty">No actions yet.</div>
              : log.map((l, i) => <div key={i} className={`papyrus-log-row ${l.includes('✗') ? 'err' : 'ok'}`}>{l}</div>)}
          </div>
        </div>
      </div>
  );

  return embedded ? panelBody : <div className="papyrus-overlay" onClick={onClose}>{panelBody}</div>;
}
