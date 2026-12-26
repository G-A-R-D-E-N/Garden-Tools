import { useCallback, useEffect, useRef, useState } from 'react';
import { errorText } from '../core/errors';
import { queryDataFiles, sourceLabel, type DataFileRow, type DataFilesPage, type OpenedDataFile } from './dataFilesClient';

export const DATA_FILE_PAGE = 400;

type Filters = { extensions: string[]; folder: string; text: string; provider: string; conflictsOnly: boolean };
type Loaded = { key: string; status: 'ready' | 'error'; error: string; page: DataFilesPage | null; items: DataFileRow[] };

// Invariant: a reply from an older filter set never lands, because every request carries the sequence number it started with.
export function useDataFileQuery(filters: Filters, refreshTick: number) {
  const [loaded, setLoaded] = useState<Loaded | null>(null);
  const [loadingMore, setLoadingMore] = useState(false);
  const sequence = useRef(0);
  const lastRefresh = useRef(refreshTick);
  const pending = useRef(false);
  const latest = useRef<Loaded | null>(null);
  const extensionKey = filters.extensions.join(',');
  const key = JSON.stringify([extensionKey, filters.folder, filters.text, filters.provider, filters.conflictsOnly, refreshTick]);

  useEffect(() => { latest.current = loaded; }, [loaded]);

  useEffect(() => {
    const id = ++sequence.current;
    const refresh = lastRefresh.current !== refreshTick;
    lastRefresh.current = refreshTick;
    pending.current = false;
    queryDataFiles({
      extensions: extensionKey ? extensionKey.split(',') : [],
      folder: filters.folder,
      text: filters.text,
      provider: filters.provider,
      conflictsOnly: filters.conflictsOnly,
      offset: 0,
      limit: DATA_FILE_PAGE,
      refresh,
    }).then(page => {
      if (id !== sequence.current) return;
      setLoaded({ key, status: 'ready', error: '', page, items: page.items });
    }, (caught: unknown) => {
      if (id !== sequence.current) return;
      setLoaded({ key, status: 'error', error: errorText(caught), page: null, items: [] });
    });
  }, [key, extensionKey, filters.folder, filters.text, filters.provider, filters.conflictsOnly, refreshTick]);

  const loadMore = useCallback(() => {
    const current = latest.current;
    if (pending.current || !current || current.key !== key || !current.page || current.items.length >= current.page.matched) return;
    pending.current = true;
    setLoadingMore(true);
    const id = sequence.current;
    queryDataFiles({
      extensions: extensionKey ? extensionKey.split(',') : [],
      folder: filters.folder,
      text: filters.text,
      provider: filters.provider,
      conflictsOnly: filters.conflictsOnly,
      offset: current.items.length,
      limit: DATA_FILE_PAGE,
    }).then(page => {
      if (id !== sequence.current) return;
      setLoaded(prev => prev && { ...prev, items: [...prev.items, ...page.items] });
    }, (caught: unknown) => {
      if (id !== sequence.current) return;
      setLoaded(prev => prev && { ...prev, error: errorText(caught) });
    }).finally(() => {
      if (id !== sequence.current) return;
      pending.current = false;
      setLoadingMore(false);
    });
  }, [key, extensionKey, filters.folder, filters.text, filters.provider, filters.conflictsOnly]);

  const fresh = loaded?.key === key;
  return {
    status: fresh ? loaded.status : 'loading' as const,
    error: fresh ? loaded.error : '',
    page: loaded?.page ?? null,
    items: loaded?.items ?? [],
    loadingMore,
    loadMore,
  };
}

// Constraint: only archived picks are copies; a loose pick is the mod's own file and saves in place.
export function useDataCopies(log: (line: string) => void) {
  const [copies, setCopies] = useState<ReadonlyMap<string, string>>(() => new Map());
  const remember = (file: OpenedDataFile) => {
    if (file.archived) setCopies(prev => new Map(prev).set(file.diskPath, sourceLabel(file)));
    log(`• opened ${file.path} from ${sourceLabel(file)}`);
  };
  return { copies, remember };
}
