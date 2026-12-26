import { useEffect, useMemo, useState } from 'react';
import { ArrowDownAZ, Eye, Hammer, X } from 'lucide-react';
import { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import { resolveInitialLanguage, toFallout4StringsCode } from '../../i18n/languages';
import '../papyrus/PapyrusPanel.css';
import '../applyscript/ApplyScriptPanel.css';
import './ItemSorterPanel.css';
import {
  DEFAULT_PATCH_NAME, DISPLAY_LIMIT, SORTER_STYLES, SUCCESS_PREFIX,
  matchesFilter, normalizePatchName, parsePreview, plannedRows, reportedRows,
  type SorterPreview, type SorterStyle,
} from './itemSorterModel';

const LANGUAGE_KEY = 'localization.language';

interface PluginInfo { name: string }

type Backend = ReturnType<typeof getBackend>;

function usePluginList(backend: Backend, onError: (error: string) => void) {
  const [plugins, setPlugins] = useState<PluginInfo[]>([]);
  useEffect(() => {
    if (!backend) return;
    let cancelled = false;
    void (async () => {
      try {
        const raw = JSON.parse(await backend.GetActivePlugins()) as Array<{ Name?: unknown }>;
        const list = raw.filter(p => typeof p?.Name === 'string' && p.Name.length > 0).map(p => ({ name: p.Name as string }));
        if (!cancelled) setPlugins(list);
      } catch (e) {
        if (!cancelled) onError('Could not list plugins: ' + errorText(e));
      }
    })();
    return () => { cancelled = true; };
  }, [backend, onError]);
  return plugins;
}

function useSorterPatch(backend: Backend, inputs: { style: SorterStyle; scopeCsv: string; target: string }) {
  const { style, scopeCsv, target } = inputs;
  const [preview, setPreview] = useState<{ key: string; data: SorterPreview } | null>(null);
  const [excluded, setExcluded] = useState<ReadonlySet<string>>(new Set());
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [message, setMessage] = useState('');

  const language = useMemo(() => localStorage.getItem(LANGUAGE_KEY) ?? toFallout4StringsCode(resolveInitialLanguage()), []);
  const inputKey = `${style}|${scopeCsv}|${target}`;
  const fresh = preview !== null && preview.key === inputKey ? preview.data : null;
  const planned = useMemo(() => (fresh ? plannedRows(fresh) : []), [fresh]);
  const reported = useMemo(() => (fresh ? reportedRows(fresh) : []), [fresh]);
  const keptCount = planned.filter(row => !excluded.has(row.key)).length;

  const runPreview = async () => {
    if (!backend || busy) return;
    if (!target) { setError('Enter a name for the new patch plugin.'); return; }
    setBusy(true);
    setError('');
    setMessage('');
    try {
      const raw = await backend.BuildSorterPatch(target, style, scopeCsv, '', '', language, true);
      setPreview({ key: inputKey, data: parsePreview(raw) });
      setExcluded(new Set());
    } catch (e) {
      setPreview(null);
      setError('Preview failed: ' + errorText(e));
    } finally {
      setBusy(false);
    }
  };

  const build = async () => {
    if (!backend || busy || !fresh || keptCount === 0) return;
    setBusy(true);
    setError('');
    setMessage('');
    try {
      const result = await backend.BuildSorterPatch(target, style, scopeCsv, Array.from(excluded).join(','), '', language, false);
      if (!result.startsWith(SUCCESS_PREFIX)) {
        setMessage(result);
        return;
      }
      await backend.SavePlugin(target, '');
      setMessage(`${result.replace(/ SavePlugin to persist\.$/, '')} Saved ${target}.`);
      setPreview(null);
    } catch (e) {
      setError('Build failed: ' + errorText(e));
    } finally {
      setBusy(false);
    }
  };

  const toggleRow = (key: string) => setExcluded(prev => {
    const next = new Set(prev);
    if (next.has(key)) next.delete(key); else next.add(key);
    return next;
  });

  return { fresh, planned, reported, excluded, keptCount, busy, error, setError, message, runPreview, build, toggleRow };
}

interface SorterInputs {
  style: SorterStyle;
  setStyle: (style: SorterStyle) => void;
  patchName: string;
  setPatchName: (name: string) => void;
  scope: string[];
  setScope: (scope: string[]) => void;
}

function SorterSide({ inputs, plugins, busy }: { inputs: SorterInputs; plugins: PluginInfo[]; busy: boolean }) {
  const { style, setStyle, patchName, setPatchName, scope, setScope } = inputs;
  return (
    <div className="applyscript-side">
      <label className="applyscript-field">Tag style
        <select className="applyscript-select" aria-label="Tag style" value={style} disabled={busy}
          onChange={e => setStyle(e.target.value as SorterStyle)}>
          {SORTER_STYLES.map(s => <option key={s.id} value={s.id}>{s.label}</option>)}
        </select>
      </label>
      <label className="applyscript-field">New patch plugin
        <input className="applyscript-input" aria-label="Patch plugin" value={patchName} disabled={busy}
          onChange={e => setPatchName(e.target.value)} />
      </label>
      <label className="applyscript-field">Only items from (none selected = all)
        <select multiple className="applyscript-select applyscript-plugins" aria-label="Plugins" value={scope}
          disabled={busy} onChange={e => setScope(Array.from(e.target.selectedOptions, o => o.value))}>
          {plugins.map(p => <option key={p.name} value={p.name}>{p.name}</option>)}
        </select>
      </label>
      <div className="applyscript-note">
        Adds a tag in front of each item name so inventory sorters can group items. Only the name changes.
        The patch is ESL-flagged; load it last.
      </div>
    </div>
  );
}

function SorterSummary({ fresh, plannedCount }: { fresh: SorterPreview; plannedCount: number }) {
  const counts = fresh.counts ?? {};
  return (
    <div className="applyscript-note">
      {plannedCount} to tag
      {counts.already_tagged ? `, ${counts.already_tagged} already tagged` : ''}
      {counts.innr_instance ? `, ${counts.innr_instance} instance-named (left alone)` : ''}
      {counts.localized_unresolved ? `, ${counts.localized_unresolved} skipped (string tables missing)` : ''}
      {fresh.truncated ? '. More items than one build holds: build, then preview again for the rest' : ''}
    </div>
  );
}

function SorterTable({ rows, excluded, onToggle }: {
  rows: ReturnType<typeof plannedRows>;
  excluded: ReadonlySet<string>;
  onToggle: (key: string) => void;
}) {
  return (
    <div className="itemsorter-table-wrap">
      <table className="itemsorter-table" aria-label="Planned name changes">
        <thead>
          <tr><th></th><th>Item</th><th>Old name</th><th>New name</th><th>Rule</th></tr>
        </thead>
        <tbody>
          {rows.slice(0, DISPLAY_LIMIT).map(row => (
            <tr key={row.key} className={excluded.has(row.key) ? 'itemsorter-excluded' : undefined}>
              <td>
                <input type="checkbox" aria-label={`Tag ${row.editorId || row.key}`}
                  checked={!excluded.has(row.key)} onChange={() => onToggle(row.key)} />
              </td>
              <td title={row.key}>{row.editorId || row.key}</td>
              <td>{row.oldName}</td>
              <td>{row.newName}</td>
              <td>{row.rule}</td>
            </tr>
          ))}
        </tbody>
      </table>
      {rows.length > DISPLAY_LIMIT && (
        <div className="applyscript-note">
          Showing the first {DISPLAY_LIMIT} of {rows.length} rows; the rest are tagged too unless the
          filter or plugin scope narrows them.
        </div>
      )}
    </div>
  );
}

function SorterReported({ rows }: { rows: ReturnType<typeof reportedRows> }) {
  return (
    <div className="applyscript-note" aria-label="Reported items">
      Not tagged: {rows.slice(0, 20).map(row => `${row.editorId || row.key} (${row.reason || row.status})`).join('; ')}
      {rows.length > 20 ? `; and ${rows.length - 20} more` : ''}
    </div>
  );
}

export default function ItemSorterPanel({ onClose }: { onClose: () => void }) {
  const backend = getBackend();
  const [scope, setScope] = useState<string[]>([]);
  const [style, setStyle] = useState<SorterStyle>('bracket');
  const [patchName, setPatchName] = useState(DEFAULT_PATCH_NAME);
  const [filter, setFilter] = useState('');
  const target = normalizePatchName(patchName);
  const scopeCsv = scope.join(',');
  const patch = useSorterPatch(backend, { style, scopeCsv, target });
  const { fresh, planned, reported, excluded, keptCount, busy, error, message } = patch;
  const plugins = usePluginList(backend, patch.setError);
  const visible = useMemo(() => planned.filter(row => matchesFilter(row, filter)), [planned, filter]);
  const inputs = { style, setStyle, patchName, setPatchName, scope, setScope };

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel applyscript-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><ArrowDownAZ size={16} /> Item Sorter</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>
        {!backend && <div className="papyrus-warn">Backend bridge not available -- run the desktop app (not the browser dev server).</div>}
        {error && <div className="papyrus-warn">{error}</div>}
        <div className="applyscript-body">
          <SorterSide inputs={inputs} plugins={plugins} busy={busy} />
          <div className="applyscript-main">
            <div className="applyscript-actions">
              <button className="papyrus-run" onClick={patch.runPreview} disabled={busy || !backend}><Eye size={13} /> Preview</button>
              <button className="papyrus-run" onClick={patch.build} disabled={busy || !backend || !fresh || keptCount === 0}>
                <Hammer size={13} /> Build patch ({keptCount})
              </button>
              <input className="applyscript-input" aria-label="Filter rows" placeholder="Filter" value={filter}
                onChange={e => setFilter(e.target.value)} disabled={!fresh} />
            </div>
            {message && <div className="applyscript-summary" role="status">{message}</div>}
            {fresh && <SorterSummary fresh={fresh} plannedCount={planned.length} />}
            {fresh && <SorterTable rows={visible} excluded={excluded} onToggle={patch.toggleRow} />}
            {reported.length > 0 && <SorterReported rows={reported} />}
          </div>
        </div>
      </div>
    </div>
  );
}
