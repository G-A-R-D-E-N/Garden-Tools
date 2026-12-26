import { useState, useEffect, useRef } from 'react';
import { Table2, X, RefreshCw, Save } from 'lucide-react';
import { getBackend, type RecordTypeEntry, type ScalarPresentation } from '../../core/backend';
import { ScalarCell } from './ScalarEditor';
import { errorText, saveReplyText } from '../../core/errors';
import { useDialogs } from '../../core/useDialogs';
import '../papyrus/PapyrusPanel.css';
import './SpreadsheetPanel.css';

const LS = (k: string, d: string) => localStorage.getItem('spreadsheet.' + k) ?? d;
const setLS = (k: string, v: string) => localStorage.setItem('spreadsheet.' + k, v);
const cellKey = (formKey: string, col: string) => `${formKey}|${col}`;
const thrownText = (e: unknown) => (e instanceof Error ? e.message : String(e));

interface GridRow { formKey: string; editorId: string; cells: string[]; editable?: boolean[]; }
interface GridData {
  columns: string[]; rows: GridRow[]; total: number; offset: number; error?: string;
  presentations?: Record<string, ScalarPresentation>;
}

type Backend = NonNullable<ReturnType<typeof getBackend>>;

function parseTypeEntry(entry: string | { signature?: unknown; count?: unknown }): RecordTypeEntry {
  if (typeof entry === 'object' && entry !== null) {
    const name = typeof entry.signature === 'string' ? entry.signature : '';
    const count = typeof entry.count === 'number' && Number.isFinite(entry.count) ? entry.count : 0;
    return { Type: name, FriendlyName: name, Count: count } as RecordTypeEntry;
  }
  const m = /^(.*?)\s*\((\d+)\)\s*$/.exec(entry);
  const name = m ? m[1] : entry;
  return { Type: name, FriendlyName: name, Count: m ? Number(m[2]) : 0 } as RecordTypeEntry;
}

async function applyEdits(backend: Backend, plugin: string, edits: Map<string, string>): Promise<string> {
  let ok = 0;
  const failures: string[] = [];
  for (const [key, value] of edits) {
    const sep = key.indexOf('|');
    const formKey = key.slice(0, sep);
    const col = key.slice(sep + 1);
    try {
      await backend.SetField(plugin, formKey, col, value);
      ok++;
    } catch (e) {
      failures.push(`${formKey}.${col}: ${thrownText(e)}`);
    }
  }

  let saveMsg = '';
  if (ok > 0) {
    try {
      const r = await backend.SavePlugin(plugin, '');
      saveMsg = ` ${saveReplyText(r)}`;
    } catch (e) {
      saveMsg = ` NOT saved to disk: ${thrownText(e)}`;
    }
  }
  return `Applied ${ok} of ${edits.size} edit(s).`
    + (failures.length ? ` ${failures.length} failed: ${failures.slice(0, 5).join('; ')}` : '')
    + saveMsg;
}

function useSpreadsheetGrid(backend: ReturnType<typeof getBackend>, plugin: string, type: string) {
  const [grid, setGrid] = useState<GridData | null>(null);
  const [offset, setOffset] = useState(0);
  const [edits, setEdits] = useState<Map<string, string>>(new Map());
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [result, setResult] = useState('');
  const loadSeqRef = useRef(0);

  const reset = () => {
    loadSeqRef.current++;
    setOffset(0);
    setGrid(null);
    setEdits(new Map());
    setError('');
    setResult('');
    setBusy(false);
  };

  const load = async (message = '', nextOffset = offset) => {
    if (!backend || !plugin.trim() || !type.trim()) return;
    const mySeq = ++loadSeqRef.current;
    setBusy(true); setError(''); setResult(''); setEdits(new Map());
    try {
      const raw = await backend.GetRecordsGrid(plugin.trim(), type.trim(), 200, nextOffset);
      if (loadSeqRef.current !== mySeq) return;
      const parsed = JSON.parse(raw) as GridData;
      if (parsed.error) throw new Error(parsed.error);
      setGrid(parsed);
      setOffset(nextOffset);
      setResult(message);
    } catch (e) {
      if (loadSeqRef.current !== mySeq) return;
      setGrid(null);
      setError([message, 'Could not load: ' + thrownText(e)].filter(Boolean).join(' '));
    } finally {
      if (loadSeqRef.current === mySeq) setBusy(false);
    }
  };

  return { grid, offset, edits, setEdits, busy, error, setError, result, setResult, loadSeqRef, reset, load };
}

function useSpreadsheetLists(backend: ReturnType<typeof getBackend>, plugin: string, setError: (message: string) => void) {
  const [plugins, setPlugins] = useState<string[]>([]);
  const [types, setTypes] = useState<RecordTypeEntry[]>([]);
  const [listedFor, setListedFor] = useState('');

  useEffect(() => {
    if (!backend) return;
    let cancelled = false;
    void (async () => {
      try {
        const activeRaw = JSON.parse(await backend.GetActivePlugins()) as Array<string | { Name?: unknown }>;
        const names = activeRaw
          .map(entry => (typeof entry === 'string' ? entry : entry?.Name))
          .filter((name): name is string => typeof name === 'string' && name.length > 0);
        if (cancelled) return;
        setPlugins(names);
      } catch (e) {
        if (!cancelled) setError('Could not list plugins: ' + errorText(e));
      }
    })();
    return () => { cancelled = true; };
  }, [backend, setError]);

  useEffect(() => {
    if (!backend) return;
    if (!plugin.trim()) return;
    let cancelled = false;
    void (async () => {
      try {
        const raw = JSON.parse(await backend.GetPluginRecordTypes(plugin.trim())) as Array<string | { signature?: unknown; count?: unknown }>;
        const parsed = raw.map(parseTypeEntry).filter(entry => entry.Type.length > 0);
        if (!cancelled) { setTypes(parsed); setListedFor(plugin); }
      } catch (e) {
        if (!cancelled) { setTypes([]); setListedFor(plugin); setError('Could not list record types for ' + plugin + ': ' + (e instanceof Error ? e.message : String(e))); }
      }
    })();
    return () => { cancelled = true; setListedFor(''); };
  }, [backend, plugin, setError]);

  const listingTypes = !!backend && !!plugin.trim() && listedFor !== plugin;
  return { plugins, types, setTypes, listingTypes };
}

interface ToolbarProps {
  pick: {
    plugin: string; type: string; plugins: string[]; types: RecordTypeEntry[]; listingTypes: boolean;
    selectPlugin: (name: string) => Promise<void>; selectType: (name: string) => Promise<void>;
  };
  status: { unavailable: boolean; saving: boolean; busy: boolean; editCount: number; viewOnly: boolean };
  onLoad: () => Promise<void>;
  onSave: () => Promise<void>;
}

function SpreadsheetToolbar({ pick, status, onLoad, onSave }: ToolbarProps) {
  const { plugin, type, plugins, types, listingTypes, selectPlugin, selectType } = pick;
  const { unavailable, saving, busy, editCount, viewOnly } = status;
  return (
    <div className="spreadsheet-toolbar">
      <select className="spreadsheet-select" value={plugin} onChange={e => selectPlugin(e.target.value)} disabled={unavailable}>
        <option value="">Choose a plugin…</option>
        {plugins.map(p => <option key={p} value={p}>{p}</option>)}
      </select>
      <select className="spreadsheet-select" value={type} onChange={e => void selectType(e.target.value)} disabled={unavailable || saving}>
        <option value="">{listingTypes ? 'Loading record types…' : 'Choose a record type…'}</option>
        {(plugin.trim() ? types : []).map(t => <option key={t.Type} value={t.Type}>{t.FriendlyName} ({t.Count})</option>)}
      </select>
      <button className="papyrus-run" onClick={() => void onLoad()} disabled={saving || busy || unavailable || !plugin.trim() || !type.trim()}>
        <RefreshCw size={13} /> {busy ? 'Loading…' : 'Load'}
      </button>
      {!viewOnly && (
        <button className="papyrus-run spreadsheet-save-btn" onClick={onSave} disabled={saving || busy || unavailable || editCount === 0}>
          <Save size={13} /> {saving ? 'Saving…' : `Save Changes (${editCount})`}
        </button>
      )}
    </div>
  );
}

interface ViewProps {
  grid: GridData | null;
  edits: Map<string, string>;
  offset: number;
  status: { unavailable: boolean; saving: boolean; busy: boolean };
  onEdit: (formKey: string, col: string, value: string) => void;
  changePage: (offset: number) => Promise<void>;
}

function SpreadsheetGrid({ grid, edits, offset, status, onEdit, changePage }: ViewProps) {
  const { unavailable, saving, busy } = status;
  return (
    <>
    {!grid ? (
      <div className="nif-view-empty">{unavailable ? 'Backend bridge unavailable.' : 'Pick a plugin and a record type, then Load.'}</div>
    ) : (
      <table className="spreadsheet-table">
        <thead>
          <tr>
            <th>EditorID</th>
            {grid.columns.map(c => <th key={c}>{c}</th>)}
          </tr>
        </thead>
        <tbody>
          {grid.rows.map(row => (
            <tr key={row.formKey}>
              <td className="spreadsheet-edid" title={row.formKey}>{row.editorId || '(no EditorID)'}</td>
              {grid.columns.map((col, i) => {
                const key = cellKey(row.formKey, col);
                const dirty = edits.has(key);
                const canEdit = row.editable?.[i] ?? true;
                const presentation = grid.presentations?.[col];
                const value = dirty ? edits.get(key)! : row.cells[i];
                return (
                  <td key={col} className={dirty ? 'spreadsheet-dirty' : ''}>
                    {presentation ? (
                      <ScalarCell presentation={presentation} value={value} disabled={!canEdit || saving || busy}
                        onValue={next => onEdit(row.formKey, col, next)} />
                    ) : (
                      <input
                        className="spreadsheet-cell-input"
                        value={value}
                        disabled={!canEdit || saving || busy}
                        title={canEdit ? undefined : 'Read-only'}
                        onChange={e => onEdit(row.formKey, col, e.target.value)}
                      />
                    )}
                  </td>
                );
              })}
            </tr>
          ))}
        </tbody>
      </table>
    )}
    {grid && (
      <div className="spreadsheet-truncated">
        <button type="button" disabled={busy || saving || offset === 0} onClick={() => void changePage(Math.max(0, offset - 200))}>Previous page</button>
        <span>Showing {grid.rows.length ? offset + 1 : 0}-{offset + grid.rows.length} of {grid.total}</span>
        <button type="button" disabled={busy || saving || offset + 200 >= grid.total} onClick={() => void changePage(offset + 200)}>Next page</button>
      </div>
    )}
    </>
  );
}

export default function SpreadsheetPanel({ onClose, initialPlugin }: { onClose: () => void; initialPlugin?: string }) {
  const backend = getBackend();
  const unavailable = !backend;
  const { confirm: askConfirm } = useDialogs();

  const [plugin, setPlugin] = useState(() => initialPlugin || LS('plugin', ''));
  const [type, setType] = useState(() => LS('type', ''));
  const [saving, setSaving] = useState(false);
  const { grid, offset, edits, setEdits, busy, error, setError, result, setResult, loadSeqRef, reset, load } =
    useSpreadsheetGrid(backend, plugin, type);

  useEffect(() => setLS('plugin', plugin), [plugin]);
  useEffect(() => setLS('type', type), [type]);

  const { plugins, types, setTypes, listingTypes } = useSpreadsheetLists(backend, plugin, setError);

  const confirmDiscard = (message: string) => edits.size === 0 || askConfirm({
    title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard', message,
  });

  const requestClose = async () => {
    if (await confirmDiscard('Closing the Spreadsheet discards the unsaved cell edits.')) onClose();
  };

  const selectPlugin = async (name: string) => {
    if (!await confirmDiscard('Switching plugins discards the unsaved cell edits.')) return;
    reset();
    setPlugin(name);
    setType('');
    setTypes([]);
  };

  const selectType = async (name: string) => {
    if (!await confirmDiscard('Switching record types discards the unsaved cell edits.')) return;
    reset();
    setType(name);
  };

  const requestLoad = async () => {
    if (await confirmDiscard('Loading the grid discards the unsaved cell edits.')) await load();
  };

  const changePage = async (nextOffset: number) => {
    if (await confirmDiscard('Changing pages discards the unsaved cell edits.')) await load('', nextOffset);
  };

  const onEdit = (formKey: string, col: string, value: string) => {
    setEdits(prev => {
      const next = new Map(prev);
      next.set(cellKey(formKey, col), value);
      return next;
    });
  };

  const save = async () => {
    if (!backend || !grid || edits.size === 0) return;
    const mySeq = loadSeqRef.current;
    setSaving(true); setError(''); setResult('');
    try {
      const summary = await applyEdits(backend, plugin.trim(), edits);
      if (loadSeqRef.current !== mySeq) return;
      await load(summary);
    } finally {
      setSaving(false);
    }
  };

  const status = { unavailable, saving, busy };
  const viewOnly = !!grid?.rows.length && grid.rows.every(row => grid.columns.every((_, i) => row.editable?.[i] === false));

  return (
    <div className="papyrus-overlay" onClick={requestClose}>
      <div className="papyrus-modal glass-panel spreadsheet-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Table2 size={16} /> Spreadsheet</span>
          <button className="papyrus-close" onClick={requestClose} title="Close"><X size={16} /></button>
        </div>

        {unavailable && <div className="papyrus-warn">Backend bridge not available -- run the desktop app (not the browser dev server).</div>}

        <SpreadsheetToolbar pick={{ plugin, type, plugins, types, listingTypes, selectPlugin, selectType }}
          status={{ ...status, editCount: edits.size, viewOnly }} onLoad={requestLoad} onSave={save} />

        {viewOnly && <div className="spreadsheet-result">View only: these cells cannot be edited here.</div>}
        {(error || result) && <div className={error ? 'papyrus-warn' : 'spreadsheet-result'}>{error || result}</div>}

        <div className="spreadsheet-body">
          <SpreadsheetGrid grid={grid} edits={edits} offset={offset} status={status} onEdit={onEdit} changePage={changePage} />
        </div>
      </div>
    </div>
  );
}
