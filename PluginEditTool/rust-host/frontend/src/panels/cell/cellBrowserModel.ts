import type { KeyboardEvent, UIEvent } from 'react';
import type {
  CellGroupSummary, CellKindFilter, CellListItem, CellSearchHit, CellSortBy, CellWorldspaceSummary,
} from '../../core/backend';
import type { CellCatalogState } from './useCellCatalog';
import { parseCellGridCoordinate } from '../../util/cellGrid';

export type CellBrowserViewMode = 'tree' | 'flat';

export type CellBrowserPaneProps = {
  pickMode: 'cell' | 'grid';
  onPickMode: (mode: 'cell' | 'grid') => void;
  cellId: string;
  onCellId: (value: string) => void;
  activeCellFormKey: string | null;
  catalog: CellCatalogState;
  kindFilter: CellKindFilter;
  onKindFilter: (kind: CellKindFilter) => void;
  worldspaceFilter: string;
  onWorldspaceFilter: (ws: string) => void;
  pluginFilter: string;
  onPluginFilter: (plugin: string) => void;
  sortBy: CellSortBy;
  onSortBy: (sort: CellSortBy) => void;
  worldspace: string;
  onWorldspace: (value: string) => void;
  wsMatches: CellSearchHit[] | null;
  wsLoading: boolean;
  gridX: string;
  gridY: string;
  onGridX: (value: string) => void;
  onGridY: (value: string) => void;
  busy: boolean;
  unavailable: boolean;
  noEnv: boolean;
  onLoad: () => void;
  onLoadGrid: () => void;
  onCreate: () => void;
  onPickItem: (item: CellListItem) => void;
  onCellMenu?: (item: CellListItem | null, x: number, y: number) => void;
  refreshToken?: number;
};

export type GroupCacheEntry = {
  items: CellListItem[];
  filtered: number;
  loading: boolean;
  seq?: number;
  error?: string;
};

export type GroupCache = { scope: string; entries: Record<string, GroupCacheEntry> };

export interface WorldTreeNode {
  id: string;
  label: string;
  sublabel: string;
  interior: boolean;
  cellCount: number;
  groups: CellGroupSummary[];
}

export const INTERIORS_NODE_ID = '__interiors__';
export const NO_GROUP_ENTRIES: Record<string, GroupCacheEntry> = {};

export function withEntry(
  prev: GroupCache,
  scope: string,
  key: string,
  entry: (current: GroupCacheEntry | undefined) => GroupCacheEntry,
): GroupCache {
  const entries = prev.scope === scope ? prev.entries : {};
  return { scope, entries: { ...entries, [key]: entry(entries[key]) } };
}

export function moveHighlight(current: number, step: 1 | -1, count: number): number {
  if (count <= 0) return -1;
  if (current < 0) return step > 0 ? 0 : count - 1;
  return Math.max(0, Math.min(count - 1, current + step));
}

export function scrollIntoNearest(el: HTMLDivElement | null) {
  el?.scrollIntoView?.({ block: 'nearest' });
}

export function groupKeyOf(group: CellGroupSummary): string {
  return `${group.interior ? 'INT' : (group.worldspaceFormKey ?? 'EXT')}::${group.name.toLowerCase()}`;
}

export function formatLocation(item: CellListItem): string {
  if (item.interior) return item.parentGroup ? `Interior · ${item.parentGroup}` : 'Interior';
  const world = item.worldspaceEditorId || item.worldspaceName || item.worldspaceFormKey || '';
  if (item.persistent) return world ? `${world} · Persistent` : 'Persistent';
  if (item.gridX !== null && item.gridY !== null) {
    return world ? `${world} (${item.gridX}, ${item.gridY})` : `(${item.gridX}, ${item.gridY})`;
  }
  return world || 'Exterior';
}

// A partial list makes a count a floor, and a zero then means nothing is known.
export function countLabel(count: number, partial?: boolean): string {
  if (!partial) return ` (${count.toLocaleString()})`;
  return count > 0 ? ` (${count.toLocaleString()}+)` : '';
}

export function primaryLabel(item: CellListItem): string {
  return item.editorId || (item.gridX !== null && item.gridY !== null ? `Wilderness (${item.gridX}, ${item.gridY})` : item.formKey);
}

function groupByWorld(groups: CellGroupSummary[]): Map<string, CellGroupSummary[]> {
  const byWorld = new Map<string, CellGroupSummary[]>();
  for (const g of groups) {
    const wid = g.interior ? INTERIORS_NODE_ID : (g.worldspaceFormKey || '__exterior__');
    const list = byWorld.get(wid);
    if (list) {
      list.push(g);
      continue;
    }
    byWorld.set(wid, [g]);
  }
  return byWorld;
}

function buildWorldNode(id: string, list: CellGroupSummary[], worldMeta: Map<string, CellWorldspaceSummary>): WorldTreeNode {
  const cellCount = list.reduce((acc, g) => acc + g.cellCount, 0);
  if (id === INTERIORS_NODE_ID) {
    return {
      id,
      label: 'Interiors',
      sublabel: `${list.length.toLocaleString()} areas`,
      interior: true,
      cellCount,
      groups: list,
    };
  }
  const meta = worldMeta.get(id);
  const label = meta ? (meta.editorId || meta.name || meta.formKey) : id;
  const sublabel = meta && meta.name && meta.name !== meta.editorId
    ? `${meta.name} · ${list.length.toLocaleString()} areas`
    : `${list.length.toLocaleString()} areas`;
  return { id, label, sublabel, interior: false, cellCount, groups: list };
}

function compareWorldNodes(a: WorldTreeNode, b: WorldTreeNode): number {
  if (a.interior !== b.interior) return a.interior ? -1 : 1;
  if (a.cellCount !== b.cellCount) return b.cellCount - a.cellCount;
  return a.label.localeCompare(b.label);
}

export function buildWorldTreeNodes(groups: CellGroupSummary[], worldspaces: CellWorldspaceSummary[]): WorldTreeNode[] {
  const byWorld = groupByWorld(groups);
  const worldMeta = new Map(worldspaces.map(w => [w.formKey, w]));
  const nodes: WorldTreeNode[] = [];
  for (const [id, list] of byWorld.entries()) {
    nodes.push(buildWorldNode(id, list, worldMeta));
  }
  nodes.sort(compareWorldNodes);
  return nodes;
}

export function groupItemsByKey(items: CellListItem[] | null | undefined): Map<string, CellListItem[]> {
  const map = new Map<string, CellListItem[]>();
  for (const item of items ?? []) {
    const key = `${item.interior ? 'INT' : (item.worldspaceFormKey ?? 'EXT')}::${(item.parentGroup || 'Wilderness').toLowerCase()}`;
    const list = map.get(key);
    if (list) {
      list.push(item);
      continue;
    }
    map.set(key, [item]);
  }
  return map;
}

export function cacheScopeOf(p: CellBrowserPaneProps): string {
  return `${p.cellId.trim()}|${p.pluginFilter}|${p.sortBy}|${p.refreshToken ?? 0}`;
}

export function isShowTree(catalog: CellCatalogState, viewMode: CellBrowserViewMode, searchActive: boolean): boolean {
  return catalog.hasCatalog && catalog.groups.length > 0 && viewMode === 'tree' && !searchActive;
}

export function isListCurrent(catalog: CellCatalogState, cellId: string): boolean {
  return catalog.itemsQuery === cellId.trim() && !catalog.loading;
}

export function visibleFlatItems(showTree: boolean, listCurrent: boolean, items: CellListItem[] | null): CellListItem[] {
  return showTree || !listCurrent ? [] : (items ?? []);
}

export function isGridInvalid(worldspace: string, gridX: string, gridY: string): boolean {
  return !worldspace.trim() || parseCellGridCoordinate(gridX) === null || parseCellGridCoordinate(gridY) === null;
}

export function isGridActionDisabled(busy: boolean, unavailable: boolean, noEnv: boolean, gridInvalid: boolean): boolean {
  return busy || unavailable || noEnv || gridInvalid;
}

export function onEnterKey(run: () => void) {
  return (event: KeyboardEvent<HTMLInputElement>) => {
    if (event.key === 'Enter') run();
  };
}

export function maybeLoadMore(event: UIEvent<HTMLDivElement>, showTree: boolean, catalog: CellCatalogState) {
  if (showTree || !catalog.hasMore || catalog.loadingMore) return;
  const el = event.currentTarget;
  if (el.scrollHeight - el.scrollTop - el.clientHeight < 140) {
    catalog.loadMore();
  }
}
