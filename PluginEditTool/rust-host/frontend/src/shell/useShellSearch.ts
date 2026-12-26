import { useCallback, useEffect, useRef, useState, type Dispatch, type SetStateAction } from 'react';
import type { LoadOrderSummary, SearchHit } from '../core/backend';
import { errorMessage } from '../core/errors';
import { selectRow, type ConflictSelection, type SelectMode } from './conflictSelection';
import { useCompareSelected } from './useConflictBatch';

const hitKey = (h: SearchHit) => `${h.FormKey}|${h.Plugin}`;
const SEARCH_ERROR_PREFIX = 'Search failed: ';
const clearSearchError = (shown: string) => (shown.startsWith(SEARCH_ERROR_PREFIX) ? '' : shown);

interface UseShellSearchParams {
  loadOrderSummary: LoadOrderSummary | null;
  setErrorStr: Dispatch<SetStateAction<string>>;
  copyMany: (items: { formKey: string; source: string; editorId?: string }[]) => Promise<boolean>;
}

export function useShellSearch({ loadOrderSummary, setErrorStr, copyMany }: UseShellSearchParams) {
  const [search, setSearch] = useState('');
  const [searchResults, setSearchResults] = useState<SearchHit[] | null>(null);
  const [searchRegex, setSearchRegex] = useState(false);
  const searchRequest = useRef(0);

  useEffect(() => {
    const q = search.trim();
    const request = ++searchRequest.current;
    if (q.length < 2) return;
    const t = setTimeout(async () => {
      const back = window.chrome?.webview?.hostObjects?.backend;
      if (!back) return;
      try {
        const hits = JSON.parse(await back.SearchRecords(q, '', searchRegex));
        if (request !== searchRequest.current) return;
        setSearchResults(hits);
        setErrorStr(clearSearchError);
      } catch (err) {
        if (request !== searchRequest.current) return;
        if (!searchRegex) setSearchResults([]);
        setErrorStr(SEARCH_ERROR_PREFIX + (errorMessage(err) ?? JSON.stringify(err)));
      }
    }, 300);
    return () => clearTimeout(t);
  }, [search, searchRegex, setErrorStr]);

  const changeSearch = useCallback((v: string) => {
    setSearch(v);
    if (v.trim().length < 2) {
      setSearchResults(null);
      setErrorStr(clearSearchError);
    }
  }, [setErrorStr]);

  const [recSel, setRecSel] = useState<ConflictSelection>({});
  const [recAnchor, setRecAnchor] = useState<string | null>(null);
  const [recHits, setRecHits] = useState<Record<string, SearchHit>>({});
  const { comparing: recComparing, view: compareView, compare: compareRecords, closeView: closeCompareView } = useCompareSelected();

  const visibleHits = searchResults ?? [];
  const visibleKeys = new Set(visibleHits.map(hitKey));
  const loadedSet = loadOrderSummary?.Plugins ? new Set(loadOrderSummary.Plugins) : null;
  const recPicked = Object.keys(recSel)
    .filter(k => recSel[k])
    .map(k => recHits[k])
    .filter(h => !loadedSet || loadedSet.has(h.Plugin));
  const recHidden = recPicked.filter(h => !visibleKeys.has(hitKey(h))).length;
  const recDupes = new Set(recPicked.map(h => h.FormKey)).size !== recPicked.length;

  const selectHit = (h: SearchHit, mode: SelectMode) => {
    const next = selectRow(visibleHits.map(hitKey), recSel, recAnchor, hitKey(h), mode);
    setRecSel(next.sel);
    setRecAnchor(next.anchor);
    setRecHits(prev => ({
      ...Object.fromEntries(visibleHits.filter(v => next.sel[hitKey(v)] && !(hitKey(v) in prev)).map(v => [hitKey(v), v])),
      ...prev,
      [hitKey(h)]: h,
    }));
  };

  const clearRecSel = () => {
    setRecSel({});
    setRecAnchor(null);
    setRecHits({});
  };

  const copyRecs = async () => {
    if (await copyMany(recPicked.map(h => ({ formKey: h.FormKey, source: h.Plugin, editorId: h.EditorID })))) {
      clearRecSel();
    }
  };

  const commandSearch = useCallback(async (q: string): Promise<SearchHit[]> => {
    const back = window.chrome?.webview?.hostObjects?.backend;
    if (!back) return [];
    try {
      return JSON.parse(await back.SearchRecords(q, ''));
    } catch (err) {
      setErrorStr(SEARCH_ERROR_PREFIX + (errorMessage(err) ?? JSON.stringify(err)));
      return [];
    }
  }, [setErrorStr]);

  return {
    search, changeSearch, searchRegex, setSearchRegex, searchResults,
    recSel, recPicked, recHidden, recDupes, recComparing, compareView,
    compareRecords, closeCompareView, selectHit, clearRecSel, copyRecs, commandSearch,
  };
}
