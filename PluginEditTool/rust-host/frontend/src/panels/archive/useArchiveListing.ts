import { useEffect, useRef, useState } from 'react';
import type { ArchiveEntry, ArchiveFilterMode, ArchiveHost } from '../../core/backend';
import { errorText } from '../../core/errors';
import { extractReplyText, parseListing } from './archiveReplies';

export const readLS = (k: string, d: string) => localStorage.getItem('archive.' + k) ?? d;
export const setLS = (k: string, v: string) => localStorage.setItem('archive.' + k, v);

export interface ArchiveOpenRequest { path: string; filter: string }

interface Loaded { path: string; filter: string; mode: ArchiveFilterMode }
type Listing = ReturnType<typeof parseListing>;

const isStale = (entries: ArchiveEntry[] | null, loaded: Loaded | null, path: string, filter: string, mode: ArchiveFilterMode) =>
  entries !== null && loaded !== null && (path.trim() !== loaded.path || filter !== loaded.filter || mode !== loaded.mode);

function useSelection(entries: ArchiveEntry[] | null) {
  const [selected, setSelected] = useState<Set<string>>(new Set());
  const toggle = (path: string) => {
    setSelected(prev => {
      const next = new Set(prev);
      if (next.has(path)) next.delete(path); else next.add(path);
      return next;
    });
  };
  const toggleAll = () => {
    if (!entries) return;
    setSelected(prev => (prev.size === entries.length ? new Set() : new Set(entries.map(e => e.path))));
  };
  return { selected, setSelected, toggle, toggleAll };
}

export function useArchiveListing(
  archive: ArchiveHost | undefined,
  openRequest: ArchiveOpenRequest | null,
  onOpenRequestHandled: (() => void) | undefined,
) {
  const [archivePath, setArchivePath] = useState(() => readLS('archivePath', ''));
  const [filter, setFilter] = useState('');
  const [filterMode, setFilterMode] = useState<ArchiveFilterMode>(() => (readLS('filterMode', 'simple') === 'wildcard' ? 'wildcard' : 'simple'));
  const [listing, setListing] = useState<Listing | null>(null);
  const entries = listing?.entries ?? null;
  const { selected, setSelected, toggle, toggleAll } = useSelection(entries);
  const [previewPath, setPreviewPath] = useState('');
  const [loaded, setLoaded] = useState<Loaded | null>(null);
  const listStale = isStale(entries, loaded, archivePath, filter, filterMode);
  const [listBusyCount, setListBusyCount] = useState(0);
  const [result, setResult] = useState('');
  const [error, setError] = useState('');
  const [lastOutDir, setLastOutDir] = useState('');
  const loadRequestRef = useRef(0);

  useEffect(() => setLS('archivePath', archivePath), [archivePath]);
  useEffect(() => setLS('filterMode', filterMode), [filterMode]);

  const editArchivePath = (p: string) => {
    setArchivePath(p);
    if (loaded && p.trim() === loaded.path) return;
    loadRequestRef.current++;
    setListing(null);
    setSelected(new Set());
    setPreviewPath('');
    setLoaded(null);
    setError('');
    setResult('');
    setLastOutDir('');
  };

  const load = async (path?: string, f?: string) => {
    const p = (path ?? archivePath).trim();
    if (!archive || !p) return;
    const requestId = ++loadRequestRef.current;
    setListBusyCount(c => c + 1);
    setError(''); setResult('');
    try {
      const raw = await archive.List(p, f ?? filter, 2000, filterMode);
      if (requestId !== loadRequestRef.current) return;
      setListing(parseListing(raw));
      setSelected(new Set());
      setPreviewPath('');
      setLoaded({ path: p, filter: f ?? filter, mode: filterMode });
    } catch (e) {
      if (requestId !== loadRequestRef.current) return;
      setListing(null);
      setError('Could not read archive: ' + errorText(e));
    } finally { setListBusyCount(c => Math.max(0, c - 1)); }
  };

  const loadRef = useRef(load);
  useEffect(() => { loadRef.current = load; });
  const [takenRequest, setTakenRequest] = useState<ArchiveOpenRequest | null>(null);
  if (openRequest !== takenRequest) {
    setTakenRequest(openRequest);
    if (openRequest) {
      setArchivePath(openRequest.path);
      setFilter(openRequest.filter);
    }
  }
  useEffect(() => {
    if (!openRequest) return;
    onOpenRequestHandled?.();
    void loadRef.current(openRequest.path, openRequest.filter);
  }, [openRequest, onOpenRequestHandled]);

  return {
    archivePath, filter, setFilter, filterMode, setFilterMode, entries, meta: listing?.meta ?? null,
    selected, toggle, toggleAll, previewPath, setPreviewPath, loaded, listStale, listBusy: listBusyCount > 0,
    result, setResult, error, lastOutDir, setLastOutDir, load, editArchivePath,
  };
}

export type ArchiveListingState = ReturnType<typeof useArchiveListing>;

export function useArchiveExtract(archive: ArchiveHost | undefined, list: ArchiveListingState) {
  const [extractBusyCount, setExtractBusyCount] = useState(0);
  const [overwrite, setOverwrite] = useState(false);
  const { archivePath, loaded, listStale, selected, lastOutDir, setResult, setLastOutDir } = list;

  const extract = async (title: string, send: (host: ArchiveHost, from: Loaded, outDir: string) => Promise<string>) => {
    if (!archive || !archivePath.trim()) return;
    if (!loaded || listStale || archivePath.trim() !== loaded.path) {
      setResult('The archive or filter changed after this list was loaded. List again before extracting.');
      setLastOutDir('');
      return;
    }
    const from = loaded;
    const outDir = await archive.BrowseForFolder(title);
    if (!outDir) return;
    setExtractBusyCount(c => c + 1);
    try {
      const reply = extractReplyText(await send(archive, from, outDir), outDir);
      setResult(reply.text);
      setLastOutDir(reply.ok ? reply.outDir : '');
    } catch (e) {
      setLastOutDir('');
      setResult('Error: ' + errorText(e));
    } finally { setExtractBusyCount(c => Math.max(0, c - 1)); }
  };

  const extractSelected = () => {
    if (selected.size === 0) return;
    const keys = JSON.stringify(Array.from(selected));
    void extract('Extract selected files to', (host, from, outDir) => host.ExtractSelected(from.path, keys, outDir, overwrite));
  };

  const extractAll = () => {
    void extract('Extract all (matching) files to', (host, from, outDir) =>
      host.ExtractAll(from.path, outDir, from.filter, 0, from.mode, overwrite));
  };

  const openOut = async () => {
    if (!archive || !lastOutDir) return;
    try {
      const error = await archive.OpenFolder(lastOutDir);
      if (error) setResult('Could not open folder: ' + error);
    } catch (e) { setResult('Could not open folder: ' + errorText(e)); }
  };

  return { extracting: extractBusyCount > 0, overwrite, setOverwrite, extractSelected, extractAll, openOut };
}
