import { useCallback, useEffect, useRef, useState, type Dispatch, type SetStateAction } from 'react';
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
  partial?: boolean;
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

type CellFilters = { query: string; kind: CellKindFilter; worldspace: string; plugin: string; sortBy: CellSortBy };

type CellCatalogMeta = {
  total: number;
  totalInteriors: number;
  totalExteriors: number;
  filtered: number;
  worldspaces: CellWorldspaceSummary[];
  groups: CellGroupSummary[];
  plugins: string[];
  partial?: boolean;
};

const EMPTY_META: CellCatalogMeta = {
  total: 0,
  totalInteriors: 0,
  totalExteriors: 0,
  filtered: 0,
  worldspaces: [],
  groups: [],
  plugins: [],
};

function listCells(cell: CellHost, { query, kind, worldspace, plugin, sortBy }: CellFilters, offset: number): Promise<string> {
  return cell.ListCells!({
    query: query.trim(),
    kind,
    worldspace,
    plugin,
    sortBy,
    sortDir: 'asc',
    offset,
    limit: CELL_PAGE_SIZE,
  });
}

function pageItems(parsed: CellListResult): CellListItem[] {
  return Array.isArray(parsed.items) ? parsed.items : [];
}

function pageMeta(parsed: CellListResult, count: number): CellCatalogMeta {
  return {
    total: parsed.total ?? count,
    totalInteriors: parsed.totalInteriors ?? 0,
    totalExteriors: parsed.totalExteriors ?? 0,
    filtered: parsed.filtered ?? count,
    worldspaces: Array.isArray(parsed.worldspaces) ? parsed.worldspaces : [],
    groups: Array.isArray(parsed.groups) ? parsed.groups : [],
    plugins: Array.isArray(parsed.plugins) ? parsed.plugins : [],
    partial: !!parsed.partial,
  };
}

async function fetchFirstPage(cell: CellHost, filters: CellFilters): Promise<{ list: CellListItem[]; meta: CellCatalogMeta }> {
  if (typeof cell.ListCells === 'function') {
    const parsed = JSON.parse(await listCells(cell, filters, 0)) as CellListResult;
    const list = pageItems(parsed);
    return { list, meta: pageMeta(parsed, list.length) };
  }
  const list = (JSON.parse(await cell.SearchCells(filters.query.trim(), 30)) as CellSearchHit[]).map(hitToItem);
  return { list, meta: { ...EMPTY_META, total: list.length, filtered: list.length } };
}

async function listGroupCells(cell: CellHost, filters: Pick<CellFilters, 'query' | 'plugin' | 'sortBy'>, group: CellGroupSummary, offset: number) {
  const raw = await cell.ListCells!({
    query: filters.query.trim(),
    kind: group.interior ? 'interior' : 'exterior',
    worldspace: group.interior ? '' : (group.worldspaceFormKey ?? ''),
    parentGroup: group.name,
    plugin: filters.plugin,
    sortBy: filters.sortBy,
    sortDir: 'asc',
    offset,
    limit: CELL_PAGE_SIZE,
  });
  const parsed = JSON.parse(raw) as CellListResult;
  return { items: pageItems(parsed), filtered: parsed.filtered ?? 0 };
}

interface LoadMoreArgs extends CellFilters {
  cell: CellHost | null | undefined;
  noEnv: boolean;
  loading: boolean;
  loadingMore: boolean;
  filtered: number;
  seqRef: { current: number };
  offsetRef: { current: number };
  onErrorRef: { current: (message: string) => void };
  setItems: Dispatch<SetStateAction<CellListItem[] | null>>;
  setLoadingMore: Dispatch<SetStateAction<boolean>>;
}

function useLoadMore({
  cell, noEnv, loading, loadingMore, filtered, query, kind, worldspace, plugin, sortBy,
  seqRef, offsetRef, onErrorRef, setItems, setLoadingMore,
}: LoadMoreArgs) {
  return useCallback(() => {
    if (!cell || noEnv || typeof cell.ListCells !== 'function' || loading || loadingMore) return;
    if (offsetRef.current >= filtered) return;
    const mySeq = seqRef.current;
    const nextOffset = offsetRef.current;
    setLoadingMore(true);
    void listCells(cell, { query, kind, worldspace, plugin, sortBy }, nextOffset).then(raw => {
      if (seqRef.current !== mySeq) return;
      const next = pageItems(JSON.parse(raw) as CellListResult);
      offsetRef.current = nextOffset + next.length;
      setItems(prev => (prev ? [...prev, ...next] : next));
    }).catch(e => {
      if (seqRef.current === mySeq) onErrorRef.current('Could not load more cells: ' + errorText(e));
    }).finally(() => {
      if (seqRef.current === mySeq) setLoadingMore(false);
    });
  }, [cell, noEnv, loading, loadingMore, filtered, query, kind, worldspace, plugin, sortBy, seqRef, offsetRef, onErrorRef, setItems, setLoadingMore]);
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
  const [meta, setMeta] = useState<CellCatalogMeta>(EMPTY_META);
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
        const { list, meta: nextMeta } = await fetchFirstPage(cell, { query, kind, worldspace, plugin, sortBy });
        if (seqRef.current !== mySeq) return;
        offsetRef.current = list.length;
        setItems(list);
        setItemsQuery(query.trim());
        setMeta(nextMeta);
      } catch (e) {
        if (seqRef.current === mySeq) {
          setItems([]);
          setItemsQuery(query.trim());
          onErrorRef.current('Could not search cells: ' + errorText(e));
        }
      } finally {
        if (seqRef.current === mySeq) setLoading(false);
      }
    }, query.trim().length > 0 ? 180 : 0);
    return () => clearTimeout(t);
  }, [cell, noEnv, query, kind, worldspace, plugin, sortBy, refreshToken]);

  const loadMore = useLoadMore({
    cell, noEnv, loading, loadingMore, filtered: meta.filtered, query, kind, worldspace, plugin, sortBy,
    seqRef, offsetRef, onErrorRef, setItems, setLoadingMore,
  });

  const fetchGroupCells = useCallback(async (group: CellGroupSummary, offset = 0) => {
    if (!cell || noEnv || typeof cell.ListCells !== 'function') {
      return { items: [], filtered: 0 };
    }
    return listGroupCells(cell, { query, plugin, sortBy }, group, offset);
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
    partial: meta.partial,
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
