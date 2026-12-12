import { useCallback, useEffect, useMemo, useState } from 'react';
import { HeartPulse, X, RefreshCw, Save, CheckCircle2, XCircle } from 'lucide-react';
import {
  getBackend, type BatchResult, type BatchRow, type EslVerdict, type LoadOrderHealthRow, type LoadOrderHealthScan,
} from '../../core/backend';
import { errorText } from '../../core/errors';
import '../papyrus/PapyrusPanel.css';
import './LoadOrderHealthPanel.css';

type SortKey = 'order' | 'name' | 'kind' | 'esl' | 'itm' | 'udr' | 'writable';

const VERDICT_LABEL: Record<EslVerdict, string> = {
  already_light: 'Already light',
  eligible: 'Can be flagged',
  needs_compaction: 'Needs compaction',
  cannot: 'Cannot',
};

const FULL_SLOTS = 254;
const LIGHT_SLOTS = 4096;

const VERDICT_RANK: Record<EslVerdict, number> = { eligible: 0, needs_compaction: 1, cannot: 2, already_light: 3 };

const count = (value: number | null) => value ?? -1;

function compareRows(a: LoadOrderHealthRow, b: LoadOrderHealthRow, key: SortKey): number {
  switch (key) {
    case 'name': return a.Name.localeCompare(b.Name);
    case 'kind': return a.Kind.localeCompare(b.Kind);
    case 'esl': return VERDICT_RANK[a.EslVerdict] - VERDICT_RANK[b.EslVerdict];
    case 'itm': return count(a.Itm) - count(b.Itm);
    case 'udr': return count(a.Udr) - count(b.Udr);
    case 'writable': return Number(b.Writable) - Number(a.Writable);
    default: return a.LoadOrder - b.LoadOrder;
  }
}

const parse = <T,>(raw: string | object): T => (typeof raw === 'string' ? JSON.parse(raw) : raw) as T;

const previewKey = (names: string[], itm: boolean, udr: boolean) =>
  [...names].sort().join('|') + `#${itm}${udr}`;

export default function LoadOrderHealthPanel({ onClose }: { onClose: () => void }) {
  const backend = getBackend();
  const [scan, setScan] = useState<LoadOrderHealthScan | null>(null);
  const [selected, setSelected] = useState<Set<string>>(new Set());
  const [sortKey, setSortKey] = useState<SortKey>('order');
  const [sortDesc, setSortDesc] = useState(false);
  const [doItm, setDoItm] = useState(true);
  const [doUdr, setDoUdr] = useState(true);
  const [preview, setPreview] = useState<{ key: string; rows: BatchRow[] } | null>(null);
  const [results, setResults] = useState<BatchRow[]>([]);
  const [staged, setStaged] = useState<string[]>([]);
  const [busy, setBusy] = useState(backend !== null);
  const [error, setError] = useState('');
  const [note, setNote] = useState('');

  const applyScan = useCallback((next: LoadOrderHealthScan) => {
    setScan(next);
    setSelected(current => new Set([...current].filter(name => next.Plugins.some(row => row.Name === name && row.Writable))));
  }, []);

  const failScan = useCallback((e: unknown) => {
    setScan(null);
    setError('Scan failed: ' + errorText(e));
  }, []);

  const runScan = useCallback(async () => {
    if (!backend) return;
    setBusy(true);
    setError('');
    try {
      applyScan(parse<LoadOrderHealthScan>(await backend.ScanLoadOrderHealth()));
    } catch (e) {
      failScan(e);
    } finally {
      setBusy(false);
    }
  }, [backend, applyScan, failScan]);

  useEffect(() => {
    if (!backend) return;
    let live = true;
    backend.ScanLoadOrderHealth()
      .then(raw => { if (live) applyScan(parse<LoadOrderHealthScan>(raw)); })
      .catch(e => { if (live) failScan(e); })
      .finally(() => { if (live) setBusy(false); });
    return () => { live = false; };
  }, [backend, applyScan, failScan]);

  const rows = useMemo(() => {
    const sorted = [...(scan?.Plugins ?? [])].sort((a, b) => compareRows(a, b, sortKey) || a.LoadOrder - b.LoadOrder);
    return sortDesc ? sorted.reverse() : sorted;
  }, [scan, sortKey, sortDesc]);

  const names = useMemo(() => rows.filter(row => selected.has(row.Name)).map(row => row.Name), [rows, selected]);
  const key = previewKey(names, doItm, doUdr);
  const previewCurrent = preview !== null && preview.key === key && names.length > 0;
  const selectable = rows.filter(row => row.Writable);

  const sortBy = (next: SortKey) => {
    if (next === sortKey) setSortDesc(desc => !desc);
    else { setSortKey(next); setSortDesc(false); }
  };

  const toggle = (name: string, on: boolean) => setSelected(current => {
    const next = new Set(current);
    if (on) next.add(name); else next.delete(name);
    return next;
  });

  const toggleAll = (on: boolean) => setSelected(on ? new Set(selectable.map(row => row.Name)) : new Set());

  const stage = (batch: BatchRow[]) => setStaged(current => [...new Set([
    ...current,
    ...batch.filter(row => row.Status === 'flagged' || row.Pending).map(row => row.Plugin),
  ])]);

  const flag = async () => {
    if (!backend || names.length === 0) return;
    setBusy(true);
    setError('');
    setNote('');
    try {
      const out = parse<BatchResult>(await backend.FlagEslBatch(names));
      setResults(out.Results);
      stage(out.Results);
      setPreview(null);
      await runScan();
    } catch (e) {
      setError('Flagging failed: ' + errorText(e));
    } finally {
      setBusy(false);
    }
  };

  const clean = async (apply: boolean) => {
    if (!backend || names.length === 0 || (!doItm && !doUdr)) return;
    if (apply && !previewCurrent) return;
    setBusy(true);
    setError('');
    setNote('');
    try {
      const out = parse<BatchResult>(await backend.CleanPluginsBatch(names, doItm, doUdr, apply));
      setResults(out.Results);
      if (apply) {
        stage(out.Results);
        setPreview(null);
        await runScan();
      } else {
        setPreview({ key, rows: out.Results });
      }
    } catch (e) {
      setError((apply ? 'Cleaning failed: ' : 'Preview failed: ') + errorText(e));
    } finally {
      setBusy(false);
    }
  };

  const save = async () => {
    if (!backend || staged.length === 0) return;
    setBusy(true);
    setError('');
    const failed: string[] = [];
    const saved: string[] = [];
    for (const name of staged) {
      try {
        const raw = await backend.SavePlugin(name, '');
        if (/"ok"\s*:\s*true/.test(typeof raw === 'string' ? raw : JSON.stringify(raw))) saved.push(name);
        else failed.push(`${name}: ${String(raw)}`);
      } catch (e) {
        failed.push(`${name}: ${errorText(e)}`);
      }
    }
    setStaged(current => current.filter(name => !saved.includes(name)));
    setBusy(false);
    await runScan();
    if (saved.length > 0) setNote(`Saved ${saved.length} plugin(s): ${saved.join(', ')}. A backup of each file was kept.`);
    if (failed.length > 0) setError('Save failed for ' + failed.join('; '));
  };

  const header = (label: string, id: SortKey) => (
    <th>
      <button className="loh-sort" onClick={() => sortBy(id)} title={`Sort by ${label}`}>
        {label}{sortKey === id ? (sortDesc ? ' ▾' : ' ▴') : ''}
      </button>
    </th>
  );

  const shown = preview ? preview.rows : results;

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel loh-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><HeartPulse size={16} /> Load Order Health</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {!backend && <div className="papyrus-warn">Backend bridge not available -- run the desktop app (not the browser dev server).</div>}

        <div className="loh-toolbar">
          <button className="sidebar-action-btn" onClick={() => void runScan()} disabled={busy || !backend}>
            <RefreshCw size={13} /> {busy ? 'Working…' : 'Rescan'}
          </button>
          <span className="loh-sep" />
          <label className="loh-check"><input type="checkbox" checked={doItm} onChange={e => setDoItm(e.target.checked)} /> Remove ITM</label>
          <label className="loh-check"><input type="checkbox" checked={doUdr} onChange={e => setDoUdr(e.target.checked)} /> Clean UDR</label>
          <button className="sidebar-action-btn" onClick={() => void flag()} disabled={busy || names.length === 0}>
            Flag selected as ESL
          </button>
          <button className="sidebar-action-btn" onClick={() => void clean(false)}
                  disabled={busy || names.length === 0 || (!doItm && !doUdr)}>
            Clean selected (preview)
          </button>
          <button className="papyrus-run" onClick={() => void clean(true)} disabled={busy || !previewCurrent}
                  title="Runs on the previewed selection only">
            Apply cleaning
          </button>
          <button className="papyrus-run" onClick={() => void save()} disabled={busy || staged.length === 0}>
            <Save size={14} /> Save staged ({staged.length})
          </button>
        </div>

        <div className="loh-body">
          {error && <div className="papyrus-banner error"><XCircle size={15} /><span className="papyrus-banner-text">{error}</span></div>}
          {note && <div className="papyrus-banner ok"><CheckCircle2 size={15} /><span className="papyrus-banner-text">{note}</span></div>}
          {scan && (
            <div className="loh-summary">
              <span><b>{scan.Totals.Plugins}</b> plugins</span>
              <span><b>{scan.Totals.Full}</b> / {FULL_SLOTS} full slots</span>
              <span><b>{scan.Totals.AlreadyLight}</b> / {LIGHT_SLOTS} light slots</span>
              <span><b>{scan.Totals.Eligible}</b> can be flagged</span>
              <span><b>{scan.Totals.NeedsCompaction}</b> need compaction</span>
              <span><b>{scan.Totals.Itm}</b> ITM</span>
              <span><b>{scan.Totals.Udr}</b> UDR</span>
            </div>
          )}
          {!scan && !error && <div className="loh-empty">{busy ? 'Scanning the load order…' : 'No scan yet.'}</div>}

          {scan && (
            <table className="loh-table">
              <thead>
                <tr>
                  <th>
                    <input type="checkbox" aria-label="Select all writable plugins"
                           checked={selectable.length > 0 && selectable.every(row => selected.has(row.Name))}
                           disabled={selectable.length === 0}
                           onChange={e => toggleAll(e.target.checked)} />
                  </th>
                  {header('Plugin', 'name')}
                  {header('Kind', 'kind')}
                  {header('ESL', 'esl')}
                  {header('ITM', 'itm')}
                  {header('UDR', 'udr')}
                  {header('Writable', 'writable')}
                </tr>
              </thead>
              <tbody>
                {rows.map(row => (
                  <tr key={row.Name} className={row.Writable ? '' : 'loh-readonly'}>
                    <td>
                      <input type="checkbox" aria-label={`Select ${row.Name}`} checked={selected.has(row.Name)}
                             disabled={!row.Writable} onChange={e => toggle(row.Name, e.target.checked)} />
                    </td>
                    <td className="loh-name">
                      {row.Name}{row.Pending ? ' *' : ''}
                      {row.Error && <div className="loh-row-error">Scan error: {row.Error}</div>}
                    </td>
                    <td>{row.Kind}</td>
                    <td title={`${row.EslReason} (${row.NativeRecords} native record(s))`}>
                      <span className={`loh-chip loh-${row.EslVerdict}`}>{VERDICT_LABEL[row.EslVerdict]}</span>
                    </td>
                    <td>{row.Error ? 'Error' : row.Itm ?? '--'}</td>
                    <td>{row.Error ? 'Error' : `${row.Udr ?? '--'}${row.DeletedNavmeshes ? ` (+${row.DeletedNavmeshes} navmesh)` : ''}`}</td>
                    <td title={row.WriteNote}>{row.Writable ? 'Yes' : 'Read-only'}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          )}

          {shown.length > 0 && (
            <div className="loh-results">
              <div className="loh-section-head">{preview ? 'Preview (nothing changed yet)' : 'Result'}</div>
              {shown.map(row => (
                <div key={row.Plugin} className={`loh-result loh-result-${row.Status}`}>
                  <b>{row.Plugin}</b> <span className="loh-status">{row.Status}</span>
                  <div className="loh-message">{row.Message}</div>
                </div>
              ))}
            </div>
          )}
        </div>
      </div>
    </div>
  );
}
