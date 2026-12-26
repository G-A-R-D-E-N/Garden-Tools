import { useCallback, useEffect, useMemo, useState, type Dispatch, type SetStateAction } from 'react';
import { HeartPulse, X, RefreshCw, Save, CheckCircle2, XCircle } from 'lucide-react';
import {
  getBackend, type BatchResult, type BatchRow, type LoadOrderHealthRow, type LoadOrderHealthScan,
} from '../../core/backend';
import { errorText } from '../../core/errors';
import { unavailableReason } from '../../core/unportedMethods';
import {
  VERDICT_LABEL, compareRows, parse, previewKey, saveStaged, stagedAfter, type SortKey,
} from './loadOrderHealthModel';
import '../papyrus/PapyrusPanel.css';
import './LoadOrderHealthPanel.css';

const FULL_SLOTS = 254;
const LIGHT_SLOTS = 4096;

type Backend = ReturnType<typeof getBackend>;

function useLoadOrderScan(backend: Backend) {
  const [scan, setScan] = useState<LoadOrderHealthScan | null>(null);
  const [selected, setSelected] = useState<Set<string>>(new Set());
  const [busy, setBusy] = useState(backend !== null);
  const [error, setError] = useState('');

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

  return { scan, selected, setSelected, busy, setBusy, error, setError, runScan };
}

function useSortedRows(scan: LoadOrderHealthScan | null) {
  const [sortKey, setSortKey] = useState<SortKey>('order');
  const [sortDesc, setSortDesc] = useState(false);

  const rows = useMemo(() => {
    const sorted = [...(scan?.Plugins ?? [])].sort((a, b) => compareRows(a, b, sortKey) || a.LoadOrder - b.LoadOrder);
    return sortDesc ? sorted.reverse() : sorted;
  }, [scan, sortKey, sortDesc]);

  const sortBy = (next: SortKey) => {
    if (next === sortKey) setSortDesc(desc => !desc);
    else { setSortKey(next); setSortDesc(false); }
  };

  return { rows, sortKey, sortDesc, sortBy };
}

type Sorting = ReturnType<typeof useSortedRows>;

function useHealthActions(
  backend: Backend,
  state: ReturnType<typeof useLoadOrderScan>,
  target: { names: string[]; doItm: boolean; doUdr: boolean },
) {
  const { setBusy, setError, runScan } = state;
  const { names, doItm, doUdr } = target;
  const [preview, setPreview] = useState<{ key: string; rows: BatchRow[] } | null>(null);
  const [results, setResults] = useState<BatchRow[]>([]);
  const [staged, setStaged] = useState<string[]>([]);
  const [note, setNote] = useState('');

  const key = previewKey(names, doItm, doUdr);
  const previewCurrent = preview !== null && preview.key === key && names.length > 0;

  const stage = (batch: BatchRow[]) => setStaged(current => stagedAfter(current, batch));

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
    const { saved, failed } = await saveStaged(backend, staged);
    setStaged(current => current.filter(name => !saved.includes(name)));
    setBusy(false);
    await runScan();
    if (saved.length > 0) setNote(`Saved ${saved.length} plugin(s): ${saved.join(', ')}. A backup of each file was kept.`);
    if (failed.length > 0) setError('Save failed for ' + failed.join('; '));
  };

  return { preview, results, staged, note, previewCurrent, flag, clean, save };
}

function SortHeader({ label, id, sorting }: { label: string; id: SortKey; sorting: Sorting }) {
  const { sortKey, sortDesc, sortBy } = sorting;
  return (
    <th>
      <button className="loh-sort" onClick={() => sortBy(id)} title={`Sort by ${label}`}>
        {label}{sortKey === id ? (sortDesc ? ' ▾' : ' ▴') : ''}
      </button>
    </th>
  );
}

function HealthRow({ row, selected, onToggle }: {
  row: LoadOrderHealthRow;
  selected: boolean;
  onToggle: (name: string, on: boolean) => void;
}) {
  return (
    <tr className={row.Writable ? '' : 'loh-readonly'}>
      <td>
        <input type="checkbox" aria-label={`Select ${row.Name}`} checked={selected}
               disabled={!row.Writable} onChange={e => onToggle(row.Name, e.target.checked)} />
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
  );
}

function HealthTable({ sorting, selected, setSelected }: {
  sorting: Sorting;
  selected: Set<string>;
  setSelected: Dispatch<SetStateAction<Set<string>>>;
}) {
  const { rows } = sorting;
  const selectable = rows.filter(row => row.Writable);

  const toggle = (name: string, on: boolean) => setSelected(current => {
    const next = new Set(current);
    if (on) next.add(name); else next.delete(name);
    return next;
  });

  const toggleAll = (on: boolean) => setSelected(on ? new Set(selectable.map(row => row.Name)) : new Set());

  return (
    <table className="loh-table">
      <thead>
        <tr>
          <th>
            <input type="checkbox" aria-label="Select all writable plugins"
                   checked={selectable.length > 0 && selectable.every(row => selected.has(row.Name))}
                   disabled={selectable.length === 0}
                   onChange={e => toggleAll(e.target.checked)} />
          </th>
          <SortHeader label="Plugin" id="name" sorting={sorting} />
          <SortHeader label="Kind" id="kind" sorting={sorting} />
          <SortHeader label="ESL" id="esl" sorting={sorting} />
          <SortHeader label="ITM" id="itm" sorting={sorting} />
          <SortHeader label="UDR" id="udr" sorting={sorting} />
          <SortHeader label="Writable" id="writable" sorting={sorting} />
        </tr>
      </thead>
      <tbody>
        {rows.map(row => <HealthRow key={row.Name} row={row} selected={selected.has(row.Name)} onToggle={toggle} />)}
      </tbody>
    </table>
  );
}

function HealthSummary({ scan }: { scan: LoadOrderHealthScan }) {
  return (
    <div className="loh-summary">
      <span><b>{scan.Totals.Plugins}</b> plugins</span>
      <span><b>{scan.Totals.Full}</b> / {FULL_SLOTS} full slots</span>
      <span><b>{scan.Totals.AlreadyLight}</b> / {LIGHT_SLOTS} light slots</span>
      <span><b>{scan.Totals.Eligible}</b> can be flagged</span>
      <span><b>{scan.Totals.NeedsCompaction}</b> need compaction</span>
      <span><b>{scan.Totals.Itm}</b> ITM</span>
      <span><b>{scan.Totals.Udr}</b> UDR</span>
    </div>
  );
}

function HealthResults({ rows, isPreview }: { rows: BatchRow[]; isPreview: boolean }) {
  return (
    <div className="loh-results">
      <div className="loh-section-head">{isPreview ? 'Preview (nothing changed yet)' : 'Result'}</div>
      {rows.map(row => (
        <div key={row.Plugin} className={`loh-result loh-result-${row.Status}`}>
          <b>{row.Plugin}</b> <span className="loh-status">{row.Status}</span>
          <div className="loh-message">{row.Message}</div>
        </div>
      ))}
    </div>
  );
}

export default function LoadOrderHealthPanel({ onClose }: { onClose: () => void }) {
  const backend = getBackend();
  const [doItm, setDoItm] = useState(true);
  const [doUdr, setDoUdr] = useState(true);
  const state = useLoadOrderScan(backend);
  const { scan, selected, setSelected, busy, error, runScan } = state;
  const sorting = useSortedRows(scan);
  const { rows } = sorting;

  const names = useMemo(() => rows.filter(row => selected.has(row.Name)).map(row => row.Name), [rows, selected]);
  const actions = useHealthActions(backend, state, { names, doItm, doUdr });
  const { preview, results, staged, note, previewCurrent, flag, clean, save } = actions;

  const shown = preview ? preview.rows : results;
  const noFlag = unavailableReason('backend', 'FlagEslBatch');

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
          <button className="sidebar-action-btn" onClick={() => void flag()} disabled={!!noFlag || busy || names.length === 0} title={noFlag}>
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
          {scan && <HealthSummary scan={scan} />}
          {!scan && !error && <div className="loh-empty">{busy ? 'Scanning the load order…' : 'No scan yet.'}</div>}

          {scan && <HealthTable sorting={sorting} selected={selected} setSelected={setSelected} />}

          {shown.length > 0 && <HealthResults rows={shown} isPreview={preview !== null} />}
        </div>
      </div>
    </div>
  );
}
