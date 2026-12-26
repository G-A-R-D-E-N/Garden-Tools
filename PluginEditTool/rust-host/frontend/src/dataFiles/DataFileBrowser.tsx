import { useEffect, useMemo, useRef, useState, type RefObject } from 'react';
import { ChevronRight, Folder, RefreshCw, Search, X as CloseIcon } from 'lucide-react';
import {
  dataFilesAvailable, sourceLabel, type DataFileRow, type DataFileSource, type DataFilesPage, type DataFolderRow,
  type DataProviderRow,
} from './dataFilesClient';
import DataSourceList from './DataSourceList';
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
  // Only callers that can open a chosen source pass this; without it the source list offers extraction alone.
  onPickSource?: (row: DataFileRow, source: DataFileSource, overwrite: boolean) => void | Promise<void>;
  onClose?: () => void;
  disabled?: boolean;
};

function crumbs(folder: string) {
  const parts = folder ? folder.split('/') : [];
  return parts.map((name, index) => ({ name, path: parts.slice(0, index + 1).join('/') }));
}

function useAutoDescend(
  autoDescendRef: RefObject<boolean>, page: DataFilesPage | null, ready: boolean, filtered: boolean,
  setFolder: (path: string) => void,
) {
  useEffect(() => {
    if (!page || !ready) return;
    const lone = page.folders.length === 1 && page.directFiles === 0;
    if (autoDescendRef.current && lone && !filtered) setFolder(page.folders[0].path);
    else autoDescendRef.current = false;
  }, [autoDescendRef, page, ready, filtered, setFolder]);
}

// Constraint: remount with a new key when the extensions change, so the folder and auto-descent start over.
// Invariant: the list, its folder counts and the mod filter all come from the one native index, so every viewer sees the same winners as the game.
export default function DataFileBrowser({ extensions, kind, onPick, onPickSource, onClose, disabled }: DataFileBrowserProps) {
  const [text, setText] = useState('');
  const [search, setSearch] = useState('');
  const [folder, setFolder] = useState('');
  const [provider, setProvider] = useState('');
  const [conflictsOnly, setConflictsOnly] = useState(false);
  const [sourcesPath, setSourcesPath] = useState('');
  const [refreshTick, setRefreshTick] = useState(0);
  const [scrollState, setScroll] = useState({ key: '', top: 0, height: FALLBACK_HEIGHT });
  const autoDescend = useRef(true);
  const listRef = useRef<HTMLDivElement>(null);
  const extensionKey = extensions.join(',');
  const filters = useMemo(
    () => ({ extensions: extensionKey ? extensionKey.split(',') : [], folder, text: search, provider, conflictsOnly }),
    [extensionKey, folder, search, provider, conflictsOnly]);
  const query = useDataFileQuery(filters, refreshTick);
  const available = dataFilesAvailable();

  useEffect(() => {
    const timer = setTimeout(() => setSearch(text.trim()), SEARCH_DELAY_MS);
    return () => clearTimeout(timer);
  }, [text]);

  const scrollKey = JSON.stringify([extensionKey, folder, search, provider, conflictsOnly]);
  useEffect(() => {
    listRef.current?.scrollTo?.({ top: 0 });
  }, [scrollKey]);

  const page = query.page;
  useAutoDescend(autoDescend, page, query.status === 'ready', Boolean(search || provider || conflictsOnly), setFolder);

  const items = query.items;
  const scroll = { top: scrollState.key === scrollKey ? scrollState.top : 0, height: scrollState.height };
  const { first, last } = visibleRange(scroll, items.length);
  const { loadMore } = query;
  useEffect(() => {
    if (page && last >= items.length - OVERSCAN && items.length < page.matched) loadMore();
  }, [last, items.length, page, loadMore]);

  const goTo = (path: string) => {
    autoDescend.current = false;
    setFolder(path);
  };
  const prefix = folder ? `${folder}/` : '';
  const label = extensions.length ? extensions.join(' ') : 'data';
  const sourcesRow = items.find(row => row.path === sourcesPath && row.sources);

  if (!available) {
    return <section className="dfb dfb-empty" aria-label={`${kind} data files`}>The data file list needs the FO4IDE app.</section>;
  }

  return (
    <section className="dfb" aria-label={`${kind} data files`}>
      <SearchBar
        kind={kind}
        label={label}
        text={text}
        provider={provider}
        providers={page?.providers ?? []}
        onText={setText}
        onProvider={value => { autoDescend.current = false; setProvider(value); }}
        conflictsOnly={conflictsOnly}
        onConflictsOnly={value => { autoDescend.current = false; setConflictsOnly(value); }}
        onRescan={() => setRefreshTick(tick => tick + 1)}
        onClose={onClose}
      />
      <Crumbs
        label={label}
        folder={folder}
        onGo={goTo}
        status={query.status === 'loading' && !page ? 'Reading the load order…' : page ? `${page.matched} of ${page.total} ${kind} files` : ''}
      />
      {query.error && <div className="dfb-error" role="alert">{query.error}</div>}
      {page && <PageNotes page={page} label={label} conflictsOnly={conflictsOnly} />}
      {page && page.folders.length > 0 && <FolderList kind={kind} folders={page.folders} onGo={goTo} />}
      <div
        className="dfb-list" ref={listRef} role="list" aria-label={`${kind} files`} aria-busy={query.status === 'loading'}
        onScroll={event => {
          const target = event.currentTarget;
          setScroll({ key: scrollKey, top: target.scrollTop, height: target.clientHeight || FALLBACK_HEIGHT });
        }}
      >
        <div style={{ height: items.length * DATA_FILE_ROW_HEIGHT, position: 'relative' }}>
          {items.slice(first, last).map((row, offset) => (
            <FileRow
              key={row.path} row={row} index={first + offset} prefix={prefix} disabled={disabled} onPick={onPick}
              sourcesOpen={row.path === sourcesPath}
              onSources={() => setSourcesPath(current => (current === row.path ? '' : row.path))}
            />
          ))}
        </div>
      </div>
      {sourcesRow && (
        <DataSourceList
          key={sourcesRow.path} row={sourcesRow} disabled={disabled}
          onOpen={onPickSource && ((source, overwrite) => void onPickSource(sourcesRow, source, overwrite))}
          onClose={() => setSourcesPath('')}
        />
      )}
    </section>
  );
}

function visibleRange(scroll: { top: number; height: number }, count: number) {
  return {
    first: Math.max(0, Math.floor(scroll.top / DATA_FILE_ROW_HEIGHT) - OVERSCAN),
    last: Math.min(count, Math.ceil((scroll.top + scroll.height) / DATA_FILE_ROW_HEIGHT) + OVERSCAN),
  };
}

function SearchBar({ kind, label, text, provider, providers, conflictsOnly, onText, onProvider, onConflictsOnly, onRescan, onClose }: {
  kind: string;
  label: string;
  text: string;
  provider: string;
  providers: DataProviderRow[];
  conflictsOnly: boolean;
  onText: (value: string) => void;
  onProvider: (value: string) => void;
  onConflictsOnly: (value: boolean) => void;
  onRescan: () => void;
  onClose?: () => void;
}) {
  return (
    <div className="dfb-bar">
      <label className="dfb-search">
        <Search size={13} aria-hidden="true" />
        <input
          aria-label={`Search ${kind} files`}
          placeholder={`Search ${label} paths, for example armor helmet`}
          value={text}
          onChange={event => onText(event.target.value)}
        />
      </label>
      <select aria-label="Filter by mod" value={provider} onChange={event => onProvider(event.target.value)}>
        <option value="">All mods and Data</option>
        {providers.map(row => <option key={row.name} value={row.name}>{row.name} ({row.count})</option>)}
        {provider && !providers.some(row => row.name === provider) && <option value={provider}>{provider}</option>}
      </select>
      <label className="dfb-conflicts" title="Only files that more than one mod or archive supplies">
        <input type="checkbox" checked={conflictsOnly} onChange={event => onConflictsOnly(event.target.checked)} /> Conflicts only
      </label>
      <button type="button" className="button" title="Rescan the Data folder or MO2 profile" onClick={onRescan}>
        <RefreshCw size={13} /> Rescan
      </button>
      {onClose && <button type="button" className="button" onClick={onClose} title="Hide the data file list"><CloseIcon size={13} /></button>}
    </div>
  );
}

function Crumbs({ label, folder, status, onGo }: {
  label: string; folder: string; status: string; onGo: (path: string) => void;
}) {
  return (
    <nav className="dfb-crumbs" aria-label="Folder path">
      <button type="button" className={folder ? '' : 'is-current'} onClick={() => onGo('')}>All {label}</button>
      {crumbs(folder).map(crumb => (
        <span key={crumb.path} className="dfb-crumb">
          <ChevronRight size={12} aria-hidden="true" />
          <button type="button" className={crumb.path === folder ? 'is-current' : ''} onClick={() => onGo(crumb.path)}>{crumb.name}</button>
        </span>
      ))}
      <span className="dfb-count" aria-live="polite">
        {status}
      </span>
    </nav>
  );
}

function PageNotes({ page, label, conflictsOnly }: { page: DataFilesPage; label: string; conflictsOnly: boolean }) {
  const skipped = page.skippedArchives ?? [];
  return (
    <>
      {page.noData && (
        <div className="dfb-note">Load a Data folder or MO2 profile first, then press Rescan.</div>
      )}
      {!page.noData && page.total === 0 && (
        <div className="dfb-note">
          {conflictsOnly ? `No conflicting ${label} files.` : `No ${label} files in the loaded Data folder or MO2 profile.`}
        </div>
      )}
      {skipped.length > 0 && (
        <div className="dfb-error" role="alert">
          Skipped {skipped.length} unreadable BA2 {skipped.length === 1 ? 'archive' : 'archives'}: {skipped.join(', ')}
        </div>
      )}
      {page.partial && skipped.length === 0 && (
        <div className="dfb-error" role="alert">The file list is partial: some archives or folders could not be read.</div>
      )}
      {page.truncated && (
        <div className="dfb-note">Only part of the file list was read, so some files may be missing. Search for one specific word to narrow it.</div>
      )}
    </>
  );
}

function FolderList({ kind, folders, onGo }: { kind: string; folders: DataFolderRow[]; onGo: (path: string) => void }) {
  return (
    <ul className="dfb-folders" aria-label={`${kind} categories`}>
      {folders.map(row => (
        <li key={row.path}>
          <button type="button" onClick={() => onGo(row.path)} title={row.path}>
            <Folder size={13} aria-hidden="true" /> <span>{row.name}</span> <span className="dfb-count">{row.count}</span>
          </button>
        </li>
      ))}
    </ul>
  );
}

function FileRow({ row, index, prefix, disabled, onPick, sourcesOpen, onSources }: {
  row: DataFileRow; index: number; prefix: string; disabled?: boolean; onPick: DataFileBrowserProps['onPick'];
  sourcesOpen: boolean; onSources: () => void;
}) {
  const top = index * DATA_FILE_ROW_HEIGHT;
  return (
    <>
      <button
        type="button"
        role="listitem"
        className={`dfb-row${row.sources ? ' has-sources' : ''}`}
        disabled={disabled}
        title={`${row.path}\n${sourceLabel(row)}`}
        style={{ top, height: DATA_FILE_ROW_HEIGHT }}
        onClick={() => void onPick(row)}
      >
        <span className="dfb-path">{row.path.startsWith(prefix) ? row.path.slice(prefix.length) : row.path}</span>
        <span className={`dfb-source${row.archive ? ' is-archived' : ''}`}>{sourceLabel(row)}</span>
      </button>
      {row.sources && (
        <button
          type="button"
          className="dfb-sources-toggle"
          style={{ top, height: DATA_FILE_ROW_HEIGHT }}
          aria-label={`Sources of ${row.path}`}
          aria-expanded={sourcesOpen}
          onClick={onSources}
        >
          {row.sources.length} sources
        </button>
      )}
    </>
  );
}
