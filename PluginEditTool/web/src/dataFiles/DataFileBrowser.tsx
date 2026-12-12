import { useEffect, useMemo, useRef, useState, type UIEvent } from 'react';
import { ChevronRight, Folder, RefreshCw, Search, X as CloseIcon } from 'lucide-react';
import { dataFilesAvailable, sourceLabel, type DataFileRow } from './dataFilesClient';
import { useDataFileQuery } from './useDataFileQuery';
import './DataFileBrowser.css';

export const DATA_FILE_ROW_HEIGHT = 24;
const FALLBACK_HEIGHT = 320;
const OVERSCAN = 8;
const SEARCH_DELAY_MS = 180;

export type DataFileBrowserProps = {
  extensions: string[];
  kind: string;
  onPick: (row: DataFileRow) => void | Promise<void>;
  onClose?: () => void;
  disabled?: boolean;
};

function crumbs(folder: string) {
  const parts = folder ? folder.split('/') : [];
  return parts.map((name, index) => ({ name, path: parts.slice(0, index + 1).join('/') }));
}

// Constraint: remount with a new key when the extensions change, so the folder and auto-descent start over.
// Invariant: the list, its folder counts and the mod filter all come from the one native index, so every viewer sees the same winners as the game.
export default function DataFileBrowser({ extensions, kind, onPick, onClose, disabled }: DataFileBrowserProps) {
  const [text, setText] = useState('');
  const [search, setSearch] = useState('');
  const [folder, setFolder] = useState('');
  const [provider, setProvider] = useState('');
  const [refreshTick, setRefreshTick] = useState(0);
  const [scrollState, setScroll] = useState({ key: '', top: 0, height: FALLBACK_HEIGHT });
  const autoDescend = useRef(true);
  const listRef = useRef<HTMLDivElement>(null);
  const extensionKey = extensions.join(',');
  const filters = useMemo(() => ({ extensions: extensionKey ? extensionKey.split(',') : [], folder, text: search, provider }),
    [extensionKey, folder, search, provider]);
  const query = useDataFileQuery(filters, refreshTick);
  const available = dataFilesAvailable();

  useEffect(() => {
    const timer = setTimeout(() => setSearch(text.trim()), SEARCH_DELAY_MS);
    return () => clearTimeout(timer);
  }, [text]);

  const scrollKey = JSON.stringify([extensionKey, folder, search, provider]);
  useEffect(() => {
    listRef.current?.scrollTo?.({ top: 0 });
  }, [scrollKey]);

  const page = query.page;
  useEffect(() => {
    if (!page || query.status !== 'ready') return;
    const lone = page.folders.length === 1 && page.directFiles === 0;
    if (autoDescend.current && lone && !search && !provider) setFolder(page.folders[0].path);
    else autoDescend.current = false;
  }, [page, query.status, search, provider]);

  const items = query.items;
  const scroll = { top: scrollState.key === scrollKey ? scrollState.top : 0, height: scrollState.height };
  const first = Math.max(0, Math.floor(scroll.top / DATA_FILE_ROW_HEIGHT) - OVERSCAN);
  const last = Math.min(items.length, Math.ceil((scroll.top + scroll.height) / DATA_FILE_ROW_HEIGHT) + OVERSCAN);
  const { loadMore } = query;
  useEffect(() => {
    if (page && last >= items.length - OVERSCAN && items.length < page.matched) loadMore();
  }, [last, items.length, page, loadMore]);

  const onScroll = (event: UIEvent<HTMLDivElement>) => {
    const target = event.currentTarget;
    setScroll({ key: scrollKey, top: target.scrollTop, height: target.clientHeight || FALLBACK_HEIGHT });
  };
  const goTo = (path: string) => {
    autoDescend.current = false;
    setFolder(path);
  };
  const prefix = folder ? `${folder}/` : '';
  const label = extensions.length ? extensions.join(' ') : 'data';

  if (!available) {
    return <section className="dfb dfb-empty" aria-label={`${kind} data files`}>The data file list needs the FO4IDE app.</section>;
  }

  return (
    <section className="dfb" aria-label={`${kind} data files`}>
      <div className="dfb-bar">
        <label className="dfb-search">
          <Search size={13} aria-hidden="true" />
          <input
            aria-label={`Search ${kind} files`}
            placeholder={`Search ${label} paths, for example armor helmet`}
            value={text}
            onChange={event => setText(event.target.value)}
          />
        </label>
        <select aria-label="Filter by mod" value={provider} onChange={event => { autoDescend.current = false; setProvider(event.target.value); }}>
          <option value="">All mods and Data</option>
          {page?.providers.map(row => <option key={row.name} value={row.name}>{row.name} ({row.count})</option>)}
          {provider && !page?.providers.some(row => row.name === provider) && <option value={provider}>{provider}</option>}
        </select>
        <button type="button" className="button" title="Rescan the Data folder or MO2 profile" onClick={() => setRefreshTick(tick => tick + 1)}>
          <RefreshCw size={13} /> Rescan
        </button>
        {onClose && <button type="button" className="button" onClick={onClose} title="Hide the data file list"><CloseIcon size={13} /></button>}
      </div>
      <nav className="dfb-crumbs" aria-label="Folder path">
        <button type="button" className={folder ? '' : 'is-current'} onClick={() => goTo('')}>All {label}</button>
        {crumbs(folder).map(crumb => (
          <span key={crumb.path} className="dfb-crumb">
            <ChevronRight size={12} aria-hidden="true" />
            <button type="button" className={crumb.path === folder ? 'is-current' : ''} onClick={() => goTo(crumb.path)}>{crumb.name}</button>
          </span>
        ))}
        <span className="dfb-count" aria-live="polite">
          {query.status === 'loading' && !page ? 'Reading the load order…' : page ? `${page.matched} of ${page.total} ${kind} files` : ''}
        </span>
      </nav>
      {query.error && <div className="dfb-error" role="alert">{query.error}</div>}
      {page?.noData && (
        <div className="dfb-note">Load a Data folder or MO2 profile first, then press Rescan.</div>
      )}
      {page && !page.noData && page.total === 0 && <div className="dfb-note">No {label} files in the loaded Data folder or MO2 profile.</div>}
      {page && page.folders.length > 0 && (
        <ul className="dfb-folders" aria-label={`${kind} categories`}>
          {page.folders.map(row => (
            <li key={row.path}>
              <button type="button" onClick={() => goTo(row.path)} title={row.path}>
                <Folder size={13} aria-hidden="true" /> <span>{row.name}</span> <span className="dfb-count">{row.count}</span>
              </button>
            </li>
          ))}
        </ul>
      )}
      <div className="dfb-list" ref={listRef} onScroll={onScroll} role="list" aria-label={`${kind} files`} aria-busy={query.status === 'loading'}>
        <div style={{ height: items.length * DATA_FILE_ROW_HEIGHT, position: 'relative' }}>
          {items.slice(first, last).map((row, offset) => (
            <button
              type="button"
              role="listitem"
              key={row.path}
              className="dfb-row"
              disabled={disabled}
              title={`${row.path}\n${sourceLabel(row)}`}
              style={{ top: (first + offset) * DATA_FILE_ROW_HEIGHT, height: DATA_FILE_ROW_HEIGHT }}
              onClick={() => void onPick(row)}
            >
              <span className="dfb-path">{row.path.startsWith(prefix) ? row.path.slice(prefix.length) : row.path}</span>
              <span className={`dfb-source${row.archive ? ' is-archived' : ''}`}>{sourceLabel(row)}</span>
            </button>
          ))}
        </div>
      </div>
    </section>
  );
}
