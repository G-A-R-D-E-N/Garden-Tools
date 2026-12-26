import { useEffect, useRef, useState } from 'react';
import { FileBox, X } from 'lucide-react';
import { getBackend, type SearchHit } from '../core/backend';
import { errorMessage } from '../core/errors';
import {
  FILTER_CATEGORIES, FILTER_FLAGS, FILTER_LIMIT, FILTER_ROLES, cleaningFilter, conflictsOnlyFilter, emptyFilter, filterArgs,
  isFilterEmpty, signaturesValid, toggled, type RecordFilter,
} from './recordFilter';

function useFilterSearch(filter: RecordFilter, idle: boolean, pluginCount: number) {
  const [hits, setHits] = useState<SearchHit[] | null>(null);
  const [error, setError] = useState('');
  const [more, setMore] = useState(false);
  const [loadingMore, setLoadingMore] = useState(false);
  const [fetchedFor, setFetchedFor] = useState<RecordFilter | null>(null);
  const request = useRef(0);
  const shown = idle ? null : hits;
  const shownError = idle ? '' : error;

  useEffect(() => {
    const mine = ++request.current;
    if (idle) return;
    const timer = setTimeout(async () => {
      const backend = getBackend();
      if (!backend) { setError('The plugin backend is not available.'); setHits([]); return; }
      setHits(null);
      setError('');
      setMore(false);
      setLoadingMore(false);
      try {
        const rows: SearchHit[] = JSON.parse(await backend.SearchRecords(...filterArgs(filter)));
        if (mine === request.current) { setHits(rows); setFetchedFor(filter); setError(''); setMore(rows.length >= FILTER_LIMIT); }
      } catch (err) {
        if (mine === request.current) { setHits([]); setError(errorMessage(err) ?? String(err)); }
      }
    }, 250);
    return () => clearTimeout(timer);
  }, [filter, idle, pluginCount]);

  const showMore = async () => {
    const backend = getBackend();
    if (!backend || !hits || fetchedFor !== filter) return;
    const mine = request.current;
    setLoadingMore(true);
    try {
      const rows: SearchHit[] = JSON.parse(await backend.SearchRecords(...filterArgs(fetchedFor, hits.length)));
      if (mine === request.current) { setHits([...hits, ...rows]); setMore(rows.length >= FILTER_LIMIT); }
    } catch (err) {
      if (mine === request.current) setError(errorMessage(err) ?? String(err));
    } finally {
      if (mine === request.current) setLoadingMore(false);
    }
  };

  return { shown, shownError, more, loadingMore, showMore, canShowMore: fetchedFor === filter };
}

type SetFilter = (patch: Partial<RecordFilter>) => void;

export default function RecordFilterPanel({ initial = null, plugins, onOpenHit, onClose }: {
  initial?: RecordFilter | null;
  plugins: string[];
  onOpenHit: (hit: SearchHit) => Promise<void>;
  onClose: () => void;
}) {
  const [filter, setFilter] = useState<RecordFilter>(() => initial ?? emptyFilter());
  const set: SetFilter = patch => setFilter(f => ({ ...f, ...patch }));
  const badSignatures = !signaturesValid(filter.signatures);
  const badBases = !signaturesValid(filter.bases);
  const idle = isFilterEmpty(filter) || badSignatures || badBases;
  const search = useFilterSearch(filter, idle, plugins.length);

  return (
    <div className="record-filter" aria-label="Record filter">
      <div className="record-filter-presets">
        <button type="button" className="sidebar-action-btn" onClick={() => setFilter(conflictsOnlyFilter())}>
          Show conflicts only
        </button>
        <button type="button" className="sidebar-action-btn" onClick={() => setFilter(cleaningFilter())}>
          Filter for cleaning
        </button>
        <button
          type="button"
          className="sidebar-action-btn"
          onClick={() => { setFilter(emptyFilter()); onClose(); }}
          title="Clear the filter and show the plugin tree again"
        >
          <X size={12} /> Remove Filter
        </button>
      </div>

      <FilterFields filter={filter} set={set} plugins={plugins} badSignatures={badSignatures} badBases={badBases} />

      <CheckGroup legend="Conflict category" options={FILTER_CATEGORIES} selected={filter.categories}
        onToggle={id => set({ categories: toggled(filter.categories, id) })} />
      <CheckGroup legend="Conflict role in the plugin" options={FILTER_ROLES} selected={filter.roles}
        onToggle={id => set({ roles: toggled(filter.roles, id) })} />
      <fieldset className="record-filter-group">
        <legend>Cleaning candidates</legend>
        <label>
          <input type="checkbox" checked={filter.deleted} onChange={() => set({ deleted: !filter.deleted })} />
          Deleted records
        </label>
        <label>
          <input type="checkbox" checked={filter.itm} onChange={() => set({ itm: !filter.itm })} />
          Identical to master (ITM)
        </label>
      </fieldset>

      <CheckGroup legend="Record flags" options={FILTER_FLAGS} selected={filter.flags}
        onToggle={id => set({ flags: toggled(filter.flags, id) })} />

      <FilterResults search={search} idle={idle} onOpenHit={onOpenHit} />
    </div>
  );
}

function FilterFields({ filter, set, plugins, badSignatures, badBases }: {
  filter: RecordFilter;
  set: SetFilter;
  plugins: string[];
  badSignatures: boolean;
  badBases: boolean;
}) {
  return (
    <>
      <label className="record-filter-field">
        Signatures
        <input
          value={filter.signatures}
          onChange={e => set({ signatures: e.target.value })}
          placeholder="NPC_, WEAP"
          aria-invalid={badSignatures}
        />
      </label>
      {badSignatures && <div className="record-filter-hint">A signature is four characters, such as NPC_.</div>}
      <label className="record-filter-field">
        Base object types
        <input
          value={filter.bases}
          onChange={e => set({ bases: e.target.value })}
          placeholder="STAT, DOOR"
          aria-invalid={badBases}
          title="Keep placed references whose base object is one of these types"
        />
      </label>
      {badBases && <div className="record-filter-hint">A base object type is four characters, such as STAT.</div>}
      <label className="record-filter-field">
        EditorID or name
        <input value={filter.text} onChange={e => set({ text: e.target.value })} placeholder="contains…" />
      </label>
      <label className="record-filter-field">
        Plugin
        <select value={filter.plugin} onChange={e => set({ plugin: e.target.value })}>
          <option value="">All plugins</option>
          {plugins.map(p => <option key={p} value={p}>{p}</option>)}
        </select>
      </label>
    </>
  );
}

function CheckGroup({ legend, options, selected, onToggle }: {
  legend: string;
  options: ReadonlyArray<readonly [string, string]>;
  selected: string[];
  onToggle: (id: string) => void;
}) {
  return (
    <fieldset className="record-filter-group">
      <legend>{legend}</legend>
      {options.map(([id, label]) => (
        <label key={id}>
          <input
            type="checkbox"
            checked={selected.includes(id)}
            onChange={() => onToggle(id)}
          />
          {label}
        </label>
      ))}
    </fieldset>
  );
}

function FilterResults({ search, idle, onOpenHit }: {
  search: ReturnType<typeof useFilterSearch>;
  idle: boolean;
  onOpenHit: (hit: SearchHit) => Promise<void>;
}) {
  const { shown, shownError, more, loadingMore, showMore, canShowMore } = search;
  return (
    <div className="records-results" aria-label="Filtered records">
      <div className="records-results-head">
        FILTERED RECORDS {shown === null ? (idle ? '' : '…') : `(${shown.length}${more ? '+' : ''})`}
      </div>
      {shownError && <div className="record-filter-hint" role="alert">{shownError}</div>}
      {idle && <div className="sidebar-empty">Pick at least one criterion, or use a preset.</div>}
      {!idle && shown === null && <div className="sidebar-empty">Filtering…</div>}
      {shown !== null && shown.length === 0 && !shownError && <div className="sidebar-empty">No matching records.</div>}
      {shown?.map((h, i) => (
        <div
          key={`${h.Plugin}:${h.FormKey}:${i}`}
          className="records-result"
          onClick={() => { void onOpenHit(h); }}
          title={`${h.FormKey} · ${h.Plugin}`}
        >
          <FileBox size={13} color="#569CD6" />
          <span className="sr-id">{h.EditorID || h.FormKey}</span>
          <span className="sr-type">{h.Type}</span>
          <span className="sr-plugin">{h.Plugin}</span>
        </div>
      ))}
      {shown !== null && more && canShowMore && (
        <button
          type="button"
          className="sidebar-action-btn"
          disabled={loadingMore}
          onClick={() => { void showMore(); }}
        >
          {loadingMore ? 'Loading…' : `Show ${FILTER_LIMIT} more`}
        </button>
      )}
    </div>
  );
}
