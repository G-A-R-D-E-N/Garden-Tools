import { list, parseJsonLoose, text } from './rpcCompatPick';

type Ref = { formId?: string; plugin?: string; formKey?: string } | null | undefined;
type RawCell = {
  plugin?: string; formId?: string; editorId?: string | null; name?: string | null;
  isInterior?: boolean; gridX?: number | null; gridY?: number | null; parentGroup?: string | null;
  worldspace?: Ref; location?: Ref;
};
type RawWorldspace = { plugin?: string; formId?: string; editorId?: string | null; name?: string | null };
type RawCellList = {
  totalCount?: number; interiorCount?: number; exteriorCount?: number; matchedCount?: number;
  offset?: number; limit?: number; returned?: number;
  groups?: unknown[]; cells?: RawCell[]; worldspaces?: RawWorldspace[];
};
export type CellListRequest = {
  worldspace?: string; plugin?: string; parentGroup?: string;
  sortBy?: string; sortDir?: string; offset?: number; limit?: number;
};
type CellItem = {
  formKey: string; editorId: string; name: string; plugin: string; interior: boolean;
  worldspaceFormKey: string | null; worldspaceEditorId: string; worldspaceName: string;
  locationFormKey: string | null; parentGroup?: string; gridX: number | null; gridY: number | null;
};
type WorldspaceInfo = Map<string, { editorId: string; name: string }>;

const rowKey = (row: { formId?: string; plugin?: string }) => `${row.formId ?? ''}:${row.plugin ?? ''}`;
const refKey = (ref: Ref): string | null =>
  ref?.formKey ?? (ref?.formId && ref?.plugin ? `${ref.formId}:${ref.plugin}` : null);
const coord = (value: unknown): number | null => (typeof value === 'number' ? value : null);

function cellItem(c: RawCell, worldspaces: WorldspaceInfo): CellItem {
  const worldspaceFormKey = refKey(c.worldspace);
  const info = worldspaces.get(worldspaceFormKey || '') ?? { editorId: '', name: '' };
  return {
    formKey: rowKey(c),
    editorId: text(c.editorId),
    name: text(c.name),
    plugin: text(c.plugin),
    interior: Boolean(c.isInterior),
    worldspaceFormKey,
    worldspaceEditorId: info.editorId,
    worldspaceName: info.name,
    locationFormKey: refKey(c.location),
    parentGroup: typeof c.parentGroup === 'string' ? c.parentGroup : undefined,
    gridX: coord(c.gridX),
    gridY: coord(c.gridY),
  };
}

function cellSortKey(item: CellItem, sortBy: string): string {
  switch (sortBy) {
    case 'name': return item.name.toLowerCase();
    case 'worldspace': return `${item.worldspaceName}${item.worldspaceFormKey ?? ''}`.toLowerCase();
    case 'grid': return `${item.gridX ?? ''}:${item.gridY ?? ''}`;
    case 'plugin': return item.plugin.toLowerCase();
    case 'formKey': return item.formKey;
    default: return item.editorId.toLowerCase();
  }
}

function sortCells(items: CellItem[], request: CellListRequest): CellItem[] {
  const sortBy = request.sortBy ?? 'relevance';
  if (sortBy === 'relevance') return items;
  const direction = request.sortDir === 'desc' ? -1 : 1;
  return [...items].sort((a, b) =>
    direction * cellSortKey(a, sortBy).localeCompare(cellSortKey(b, sortBy), undefined, { numeric: true }));
}

function filterCells(items: CellItem[], request: CellListRequest): CellItem[] {
  const ws = (request.worldspace ?? '').trim();
  const plugin = (request.plugin ?? '').trim().toLowerCase();
  const parentGroup = (request.parentGroup ?? '').trim();
  return items.filter(item =>
    (!ws || [item.worldspaceFormKey, item.worldspaceEditorId, item.worldspaceName].includes(ws))
    && (!plugin || item.plugin.toLowerCase() === plugin)
    && (!parentGroup || item.parentGroup === parentGroup));
}

const positive = (value: unknown): number | undefined => (typeof value === 'number' && value > 0 ? value : undefined);
const numberOr = (value: unknown, fallback: number): number => (typeof value === 'number' ? value : fallback);

function cellPage(raw: RawCellList, items: CellItem[], request: CellListRequest | null) {
  if (!request) {
    return {
      filtered: raw.matchedCount ?? items.length,
      offset: numberOr(raw.offset, 0),
      limit: numberOr(raw.limit, items.length),
      returned: numberOr(raw.returned, items.length),
      items,
    };
  }
  const filtered = sortCells(filterCells(items, request), request);
  const narrowed = [request.worldspace, request.plugin, request.parentGroup].some(v => (v ?? '').trim());
  const matched = narrowed ? filtered.length : numberOr(raw.matchedCount, filtered.length);
  const offset = positive(request.offset) ?? numberOr(raw.offset, 0);
  const limit = positive(request.limit) ?? numberOr(raw.limit, filtered.length);
  const page = filtered.slice(offset, offset + limit);
  return { filtered: matched, offset, limit, returned: page.length, items: page };
}

function cellListResult(raw: RawCellList, request: CellListRequest | null): string {
  const wsRows = list(raw.worldspaces) as RawWorldspace[];
  const info: WorldspaceInfo = new Map(
    wsRows.map(w => [rowKey(w), { editorId: text(w.editorId), name: text(w.name) }]));
  const items = (raw.cells ?? []).map(c => cellItem(c, info));
  const counts = new Map<string, number>();
  for (const { worldspaceFormKey: key } of items) {
    if (key) counts.set(key, (counts.get(key) ?? 0) + 1);
  }
  const worldspaces = wsRows.map(w => ({
    formKey: rowKey(w),
    editorId: text(w.editorId),
    name: text(w.name),
    cellCount: counts.get(rowKey(w)) ?? 0,
  }));
  return JSON.stringify({
    total: raw.totalCount ?? items.length,
    totalInteriors: raw.interiorCount ?? 0,
    totalExteriors: raw.exteriorCount ?? 0,
    ...cellPage(raw, items, request),
    worldspaces,
    groups: list(raw.groups),
    plugins: [...new Set(items.map(i => i.plugin).filter(Boolean))],
    // Set when the host's row limit cut matches off, so worldspace counts and plugins cover only the rows sent.
    partial: (raw.matchedCount ?? 0) > items.length,
  });
}

/** Rust cell.ListCells `{ cells, worldspaces, totalCount, ... }` -> classic `CellListResult` JSON string. */
export function adaptCellList(value: unknown, request: CellListRequest | null): string | undefined {
  const raw = parseJsonLoose(value) as RawCellList | null;
  if (!raw || typeof raw !== 'object' || !Array.isArray(raw.cells)) return undefined;
  return cellListResult(raw, request);
}
