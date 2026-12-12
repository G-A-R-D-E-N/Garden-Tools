import { useCallback, useEffect, useRef, useState } from 'react';
import type {
  CellGroupSummary,
  CellHost,
  CellKindFilter,
  CellListItem,
  CellListResult,
  CellSearchHit,
  CellSortBy,
  CellWorldspaceSummary,
} from '../../core/backend';
import { errorText } from '../../core/errors';

export const CELL_PAGE_SIZE = 250;

export type CellCatalogState = {
  items: CellListItem[] | null;
  itemsQuery: string | null;
  loading: boolean;
  loadingMore: boolean;
  hasCatalog: boolean;
  total: number;
  totalInteriors: number;
  totalExteriors: number;
  filtered: number;
  hasMore: boolean;
  worldspaces: CellWorldspaceSummary[];
  groups: CellGroupSummary[];
  plugins: string[];
  loadMore: () => void;
  fetchGroupCells: (group: CellGroupSummary, offset?: number) => Promise<{ items: CellListItem[]; filtered: number }>;
};

function hitToItem(hit: CellSearchHit): CellListItem {
  return {
    formKey: hit.FormKey,
    editorId: hit.EditorID,
    name: hit.Name,
    plugin: hit.Plugin,
    interior: false,
    worldspaceFormKey: null,
    worldspaceEditorId: '',
    worldspaceName: '',
    gridX: null,
    gridY: null,
  };
}

export function useCellCatalog(
  cell: CellHost | null | undefined,
  noEnv: boolean,
  query: string,
  kind: CellKindFilter,
  worldspace: string,
  plugin: string,
  sortBy: CellSortBy,
  onError: (message: string) => void,
  refreshToken = 0,
): CellCatalogState {
  const [items, setItems] = useState<CellListItem[] | null>(null);
  const [itemsQuery, setItemsQuery] = useState<string | null>(null);
  const [loading, setLoading] = useState(false);
  const [loadingMore, setLoadingMore] = useState(false);
  const [meta, setMeta] = useState({
    total: 0,
    totalInteriors: 0,
    totalExteriors: 0,
    filtered: 0,
    worldspaces: [] as CellWorldspaceSummary[],
    groups: [] as CellGroupSummary[],
    plugins: [] as string[],
  });
  const filterKey = JSON.stringify([noEnv, query, kind, worldspace, plugin, sortBy, refreshToken]);
  const [lastFilterKey, setLastFilterKey] = useState(filterKey);
  if (lastFilterKey !== filterKey) {
    setLastFilterKey(filterKey);
    setLoadingMore(false);
  }
  const seqRef = useRef(0);
  const offsetRef = useRef(0);
  const onErrorRef = useRef(onError);
  useEffect(() => { onErrorRef.current = onError; }, [onError]);

  const hasCatalog = !!cell && typeof cell.ListCells === 'function';

  useEffect(() => {
    if (!cell || noEnv) {
      seqRef.current++;
      return;
    }
    const mySeq = ++seqRef.current;
    offsetRef.current = 0;
    const t = setTimeout(async () => {
      setLoading(true);
      try {
        if (typeof cell.ListCells === 'function') {
          const raw = await cell.ListCells({
            query: query.trim(),
            kind,
            worldspace,
            plugin,
            sortBy,
            sortDir: 'asc',
            offset: 0,
            limit: CELL_PAGE_SIZE,
          });
          if (seqRef.current !== mySeq) return;
          const parsed = JSON.parse(raw) as CellListResult;
          const list = Array.isArray(parsed.items) ? parsed.items : [];
          offsetRef.current = list.length;
          setItems(list);
          setItemsQuery(query.trim());
          setMeta({
            total: parsed.total ?? list.length,
            totalInteriors: parsed.totalInteriors ?? 0,
            totalExteriors: parsed.totalExteriors ?? 0,
            filtered: parsed.filtered ?? list.length,
            worldspaces: Array.isArray(parsed.worldspaces) ? parsed.worldspaces : [],
            groups: Array.isArray(parsed.groups) ? parsed.groups : [],
            plugins: Array.isArray(parsed.plugins) ? parsed.plugins : [],
          });
        } else {
          const raw = await cell.SearchCells(query.trim(), 30);
          if (seqRef.current !== mySeq) return;
          const hits = JSON.parse(raw) as CellSearchHit[];
          const list = hits.map(hitToItem);
          offsetRef.current = list.length;
          setItems(list);
          setItemsQuery(query.trim());
          setMeta({
            total: list.length,
            totalInteriors: 0,
            totalExteriors: 0,
            filtered: list.length,
            worldspaces: [],
            groups: [],
            plugins: [],
          });
        }
      } catch (e) {
        if (seqRef.current === mySeq) {
          setItems([]);
          setItemsQuery(query.trim());
          onErrorRef.current('Could not search cells: ' + errorText(e));
        }
      } finally {
        if (seqRef.current === mySeq) setLoading(false);
      }
    }, 200);
    return () => clearTimeout(t);
  }, [cell, noEnv, query, kind, worldspace, plugin, sortBy, refreshToken]);

  const loadMore = useCallback(() => {
    if (!cell || noEnv || typeof cell.ListCells !== 'function' || loading || loadingMore) return;
    if (offsetRef.current >= meta.filtered) return;
    const mySeq = seqRef.current;
    const nextOffset = offsetRef.current;
    setLoadingMore(true);
    void cell.ListCells({
      query: query.trim(),
      kind,
      worldspace,
      plugin,
      sortBy,
      sortDir: 'asc',
      offset: nextOffset,
      limit: CELL_PAGE_SIZE,
    }).then(raw => {
      if (seqRef.current !== mySeq) return;
      const parsed = JSON.parse(raw) as CellListResult;
      const next = Array.isArray(parsed.items) ? parsed.items : [];
      offsetRef.current = nextOffset + next.length;
      setItems(prev => (prev ? [...prev, ...next] : next));
    }).catch(e => {
      if (seqRef.current === mySeq) onErrorRef.current('Could not load more cells: ' + errorText(e));
    }).finally(() => {
      if (seqRef.current === mySeq) setLoadingMore(false);
    });
  }, [cell, noEnv, loading, loadingMore, meta.filtered, query, kind, worldspace, plugin, sortBy]);

  const fetchGroupCells = useCallback(async (group: CellGroupSummary, offset = 0) => {
    if (!cell || noEnv || typeof cell.ListCells !== 'function') {
      return { items: [], filtered: 0 };
    }
    const raw = await cell.ListCells({
      query: query.trim(),
      kind: group.interior ? 'interior' : 'exterior',
      worldspace: group.interior ? '' : (group.worldspaceFormKey ?? ''),
      parentGroup: group.name,
      plugin,
      sortBy,
      sortDir: 'asc',
      offset,
      limit: CELL_PAGE_SIZE,
    });
    const parsed = JSON.parse(raw) as CellListResult;
    return {
      items: Array.isArray(parsed.items) ? parsed.items : [],
      filtered: parsed.filtered ?? 0,
    };
  }, [cell, noEnv, query, plugin, sortBy]);

  return {
    items,
    itemsQuery,
    loading: !noEnv && !!cell && loading,
    loadingMore,
    hasCatalog,
    total: meta.total,
    totalInteriors: meta.totalInteriors,
    totalExteriors: meta.totalExteriors,
    filtered: meta.filtered,
    hasMore: hasCatalog && items !== null && items.length < meta.filtered,
    worldspaces: meta.worldspaces,
    groups: meta.groups,
    plugins: meta.plugins,
    loadMore,
    fetchGroupCells,
  };
}

export function useWorldspaceSearch(
  cell: CellHost | null | undefined,
  enabled: boolean,
  query: string,
  onError: (message: string) => void,
): { matches: CellSearchHit[] | null; loading: boolean } {
  const [matches, setMatches] = useState<CellSearchHit[] | null>(null);
  const [loading, setLoading] = useState(false);
  const seq = useRef(0);
  useEffect(() => {
    if (!cell || !enabled) { seq.current++; return; }
    const mySeq = ++seq.current;
    const t = setTimeout(async () => {
      setLoading(true);
      try {
        const raw = await cell.SearchWorldspaces(query.trim(), 100);
        if (seq.current !== mySeq) return;
        setMatches(JSON.parse(raw) as CellSearchHit[]);
      } catch (e) {
        if (seq.current === mySeq) { setMatches([]); onError('Could not search worldspaces: ' + errorText(e)); }
      } finally {
        if (seq.current === mySeq) setLoading(false);
      }
    }, 250);
    return () => clearTimeout(t);
  }, [query, cell, enabled, onError]);
  return { matches, loading };
}
