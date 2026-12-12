import { useMemo, useRef, useState, type KeyboardEvent, type UIEvent } from 'react';
import { ChevronDown, ChevronRight, FolderTree, Globe, Home, List, MapPin, Play, Search } from 'lucide-react';
import type { CellGroupSummary, CellKindFilter, CellListItem, CellSearchHit, CellSortBy } from '../../core/backend';
import type { CellCatalogState } from './useCellCatalog';
import { parseCellGridCoordinate } from '../../util/cellGrid';
import { errorText } from '../../core/errors';

type Props = {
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

type GroupCacheEntry = {
  items: CellListItem[];
  filtered: number;
  loading: boolean;
  seq?: number;
  error?: string;
};

type GroupCache = { scope: string; entries: Record<string, GroupCacheEntry> };

const INTERIORS_NODE_ID = '__interiors__';
const NO_GROUP_ENTRIES: Record<string, GroupCacheEntry> = {};

function withEntry(
  prev: GroupCache,
  scope: string,
  key: string,
  entry: (current: GroupCacheEntry | undefined) => GroupCacheEntry,
): GroupCache {
  const entries = prev.scope === scope ? prev.entries : {};
  return { scope, entries: { ...entries, [key]: entry(entries[key]) } };
}

function moveHighlight(current: number, step: 1 | -1, count: number): number {
  if (count <= 0) return -1;
  if (current < 0) return step > 0 ? 0 : count - 1;
  return Math.max(0, Math.min(count - 1, current + step));
}

function scrollIntoNearest(el: HTMLDivElement | null) {
  el?.scrollIntoView?.({ block: 'nearest' });
}

function groupKeyOf(group: CellGroupSummary): string {
  return `${group.interior ? 'INT' : (group.worldspaceFormKey ?? 'EXT')}::${group.name.toLowerCase()}`;
}

function formatLocation(item: CellListItem): string {
  if (item.interior) return item.parentGroup ? `Interior · ${item.parentGroup}` : 'Interior';
  const world = item.worldspaceEditorId || item.worldspaceName || item.worldspaceFormKey || '';
  if (item.persistent) return world ? `${world} · Persistent` : 'Persistent';
  if (item.gridX !== null && item.gridY !== null) {
    return world ? `${world} (${item.gridX}, ${item.gridY})` : `(${item.gridX}, ${item.gridY})`;
  }
  return world || 'Exterior';
}

export default function CellBrowserPane(p: Props) {
  const {
    pickMode, cellId, activeCellFormKey, catalog, kindFilter, worldspaceFilter,
    pluginFilter, sortBy, worldspace, wsMatches, wsLoading, gridX, gridY,
    busy, unavailable, noEnv,
  } = p;

  const [viewMode, setViewMode] = useState<'tree' | 'flat'>('tree');
  const [expandedWorlds, setExpandedWorlds] = useState<Set<string>>(() => new Set([INTERIORS_NODE_ID]));
  const [expandedGroups, setExpandedGroups] = useState<Set<string>>(() => new Set());
  const cacheScope = `${cellId.trim()}|${pluginFilter}|${sortBy}|${p.refreshToken ?? 0}`;
  const [cacheState, setGroupCache] = useState<GroupCache>({ scope: cacheScope, entries: {} });
  const groupCache = cacheState.scope === cacheScope ? cacheState.entries : NO_GROUP_ENTRIES;
  const groupSeqRef = useRef(0);

  const searchActive = cellId.trim().length > 0;
  const showTree = catalog.hasCatalog && catalog.groups.length > 0 && viewMode === 'tree' && !searchActive;
  const highlightScope = `${cacheScope}|${kindFilter}|${worldspaceFilter}|${sortBy}|${cellId}`;
  const [highlightState, setHighlightState] = useState({ scope: '', index: -1 });
  const highlight = highlightState.scope === highlightScope ? highlightState.index : -1;
  const listCurrent = catalog.itemsQuery === cellId.trim() && !catalog.loading;
  const flatItems = showTree || !listCurrent ? [] : (catalog.items ?? []);

  const handleSearchKey = (e: KeyboardEvent<HTMLInputElement>) => {
    if ((e.key === 'ArrowDown' || e.key === 'ArrowUp') && flatItems.length > 0) {
      e.preventDefault();
      setHighlightState({ scope: highlightScope, index: moveHighlight(highlight, e.key === 'ArrowDown' ? 1 : -1, flatItems.length) });
      return;
    }
    if (e.key !== 'Enter') return;
    const picked = highlight >= 0 ? flatItems[highlight] : (searchActive && sortBy === 'relevance' ? flatItems[0] : undefined);
    if (picked) p.onPickItem(picked);
    else p.onLoad();
  };

  const worldTreeNodes = useMemo(() => {
    const byWorld = new Map<string, CellGroupSummary[]>();
    for (const g of catalog.groups) {
      const wid = g.interior ? INTERIORS_NODE_ID : (g.worldspaceFormKey || '__exterior__');
      const list = byWorld.get(wid);
      if (list) list.push(g);
      else byWorld.set(wid, [g]);
    }
    const worldMeta = new Map(catalog.worldspaces.map(w => [w.formKey, w]));
    const nodes: Array<{
      id: string;
      label: string;
      sublabel: string;
      interior: boolean;
      cellCount: number;
      groups: CellGroupSummary[];
    }> = [];
    for (const [wid, groups] of byWorld.entries()) {
      const cellCount = groups.reduce((acc, g) => acc + g.cellCount, 0);
      if (wid === INTERIORS_NODE_ID) {
        nodes.push({
          id: wid,
          label: 'Interiors',
          sublabel: `${groups.length.toLocaleString()} areas`,
          interior: true,
          cellCount,
          groups,
        });
      } else {
        const meta = worldMeta.get(wid);
        const label = meta ? (meta.editorId || meta.name || meta.formKey) : wid;
        const sublabel = meta && meta.name && meta.name !== meta.editorId
          ? `${meta.name} · ${groups.length.toLocaleString()} areas`
          : `${groups.length.toLocaleString()} areas`;
        nodes.push({ id: wid, label, sublabel, interior: false, cellCount, groups });
      }
    }
    nodes.sort((a, b) => {
      if (a.interior !== b.interior) return a.interior ? -1 : 1;
      if (a.cellCount !== b.cellCount) return b.cellCount - a.cellCount;
      return a.label.localeCompare(b.label);
    });
    return nodes;
  }, [catalog.groups, catalog.worldspaces]);

  const loadedItemsByGroup = useMemo(() => {
    const map = new Map<string, CellListItem[]>();
    for (const item of catalog.items ?? []) {
      const key = `${item.interior ? 'INT' : (item.worldspaceFormKey ?? 'EXT')}::${(item.parentGroup || 'Wilderness').toLowerCase()}`;
      const list = map.get(key);
      if (list) list.push(item);
      else map.set(key, [item]);
    }
    return map;
  }, [catalog.items]);

  const toggleWorld = (worldId: string) => {
    setExpandedWorlds(prev => {
      const next = new Set(prev);
      if (next.has(worldId)) next.delete(worldId);
      else next.add(worldId);
      return next;
    });
  };

  const loadGroupSlice = (group: CellGroupSummary, offset: number) => {
    const key = groupKeyOf(group);
    const requestScope = cacheScope;
    const seq = ++groupSeqRef.current;
    setGroupCache(prev => withEntry(prev, requestScope, key, current => ({
      items: offset > 0 ? (current?.items ?? []) : [],
      filtered: current?.filtered ?? group.cellCount,
      loading: true,
      seq,
    })));
    const settle = (entry: (current: GroupCacheEntry) => GroupCacheEntry) => {
      setGroupCache(prev => {
        const current = prev.scope === requestScope ? prev.entries[key] : undefined;
        return current?.seq === seq ? withEntry(prev, requestScope, key, () => entry(current)) : prev;
      });
    };
    void catalog.fetchGroupCells(group, offset).then(res => {
      settle(current => ({
        items: [...(offset > 0 ? current.items : []), ...res.items],
        filtered: res.filtered,
        loading: false,
        seq,
      }));
    }).catch(e => {
      settle(current => ({ ...current, loading: false, error: errorText(e) }));
    });
  };

  const toggleGroup = (group: CellGroupSummary) => {
    const key = groupKeyOf(group);
    const willOpen = !expandedGroups.has(key);
    setExpandedGroups(prev => {
      const next = new Set(prev);
      if (willOpen) next.add(key);
      else next.delete(key);
      return next;
    });
    if (willOpen && !groupCache[key]) {
      const inline = loadedItemsByGroup.get(key);
      if (inline && inline.length >= group.cellCount) {
        setGroupCache(prev => withEntry(prev, cacheScope, key, () => (
          { items: inline, filtered: inline.length, loading: false }
        )));
      } else {
        loadGroupSlice(group, 0);
      }
    }
  };

  const gridInvalid = !worldspace.trim()
    || parseCellGridCoordinate(gridX) === null
    || parseCellGridCoordinate(gridY) === null;

  const handleScroll = (event: UIEvent<HTMLDivElement>) => {
    if (showTree || !catalog.hasMore || catalog.loadingMore) return;
    const el = event.currentTarget;
    if (el.scrollHeight - el.scrollTop - el.clientHeight < 140) {
      catalog.loadMore();
    }
  };

  const renderCellRow = (item: CellListItem, key: string, nested: boolean, highlighted = false) => {
    const active = activeCellFormKey === item.formKey;
    const primary = item.editorId || (item.gridX !== null && item.gridY !== null ? `Wilderness (${item.gridX}, ${item.gridY})` : item.formKey);
    return (
      <div
        key={key}
        className={`cell-suggest-row cell-catalog-row${nested ? ' cell-tree-leaf' : ''}${active ? ' selected' : ''}${highlighted ? ' highlighted' : ''}`}
        ref={highlighted ? scrollIntoNearest : undefined}
        onClick={() => p.onPickItem(item)}
        onContextMenu={p.onCellMenu ? e => {
          e.preventDefault();
          e.stopPropagation();
          p.onCellMenu?.(item, e.clientX, e.clientY);
        } : undefined}
        title={`${primary}${item.name ? ` — ${item.name}` : ''} [${item.formKey}]`}
      >
        <div className="cell-catalog-row-main">
          <span className="cell-suggest-id">{primary}</span>
          {item.name && <span className="cell-suggest-name">"{item.name}"</span>}
          <span className="cell-suggest-plugin">{item.plugin}</span>
        </div>
        {catalog.hasCatalog && (
          <div className="cell-catalog-row-meta">
            <span className={`cell-kind-tag ${item.interior ? 'interior' : 'exterior'}`}>
              {formatLocation(item)}
            </span>
            <span className="cell-formkey-tag">{item.formKey}</span>
          </div>
        )}
      </div>
    );
  };

  return (
    <div className="cell-browser-root">
      <div className="cell-mode-tabs">
        <button
          className={`cell-mode-tab${pickMode === 'cell' ? ' active' : ''}`}
          onClick={() => p.onPickMode('cell')}
        >
          All cells{catalog.hasCatalog && catalog.total > 0 ? ` (${catalog.total.toLocaleString()})` : ''}
        </button>
        <button
          className={`cell-mode-tab${pickMode === 'grid' ? ' active' : ''}`}
          onClick={() => p.onPickMode('grid')}
          title="Jump to or create an exterior cell by worldspace + grid coordinate"
        >
          Exterior grid
        </button>
      </div>

      {pickMode === 'grid' && (
        <div className="cell-grid-pane">
          <div className="cell-dropdown">
            <div className="cell-dropdown-search">
              <Search size={13} className="cell-search-icon" />
              <input
                value={worldspace}
                onChange={e => p.onWorldspace(e.target.value)}
                placeholder={noEnv ? 'Load a modlist first…' : 'Search worldspaces…'}
                disabled={unavailable || noEnv}
                onKeyDown={e => { if (e.key === 'Enter') p.onLoadGrid(); }}
              />
              {wsLoading && <span className="cell-dropdown-spinner" title="Updating…" />}
            </div>
            <div className="cell-dropdown-list cell-dropdown-list-short">
              {noEnv || unavailable ? (
                <div className="cell-suggest-empty">
                  {unavailable ? 'Cell bridge unavailable.' : 'Load a modlist to browse worldspaces.'}
                </div>
              ) : wsMatches === null ? (
                <div className="cell-suggest-empty">Loading…</div>
              ) : wsMatches.length === 0 ? (
                <div className="cell-suggest-empty">No matching worldspaces.</div>
              ) : (
                wsMatches.map((h, i) => (
                  <div
                    key={`${h.FormKey}:${i}`}
                    className={`cell-suggest-row${worldspace.trim() === h.FormKey ? ' selected' : ''}`}
                    onClick={() => p.onWorldspace(h.FormKey)}
                  >
                    <span className="cell-suggest-id">{h.EditorID || h.FormKey}</span>
                    {h.Name && <span className="cell-suggest-name">"{h.Name}"</span>}
                    <span className="cell-suggest-plugin">{h.Plugin}</span>
                  </div>
                ))
              )}
            </div>
          </div>
          <div className="cell-grid-inputs">
            <label>
              X
              <input
                type="number"
                value={gridX}
                onChange={e => p.onGridX(e.target.value)}
                disabled={unavailable || noEnv}
                onKeyDown={e => { if (e.key === 'Enter') p.onLoadGrid(); }}
              />
            </label>
            <label>
              Y
              <input
                type="number"
                value={gridY}
                onChange={e => p.onGridY(e.target.value)}
                disabled={unavailable || noEnv}
                onKeyDown={e => { if (e.key === 'Enter') p.onLoadGrid(); }}
              />
            </label>
          </div>
          <div className="cell-grid-actions">
            <button
              className="papyrus-run cell-load-btn"
              onClick={() => p.onLoadGrid()}
              disabled={busy || unavailable || noEnv || gridInvalid}
            >
              <Play size={14} /> {busy ? 'Loading…' : 'Load Cell'}
            </button>
            <button
              className="papyrus-run cell-load-btn"
              onClick={() => p.onCreate()}
              disabled={busy || unavailable || noEnv || gridInvalid}
              title="Create a new exterior CELL via CreateRecord with worldspace FormKey, x, and y"
            >
              <Play size={14} /> {busy ? 'Working…' : 'Create exterior CELL'}
            </button>
          </div>
        </div>
      )}

      {pickMode === 'cell' && (
        <div className="cell-catalog-pane">
          <div className="cell-dropdown cell-catalog-box">
            <div className="cell-dropdown-search">
              <Search size={13} className="cell-search-icon" />
              <input
                value={cellId}
                onChange={e => p.onCellId(e.target.value)}
                placeholder={noEnv ? 'Load a modlist first…' : 'Search cells, locations (e.g. GunnerPlaza), or X,Y…'}
                disabled={unavailable || noEnv}
                onKeyDown={handleSearchKey}
                aria-label="Search cells"
              />
              {catalog.loading && <span className="cell-dropdown-spinner" title="Updating…" />}
            </div>

            {catalog.hasCatalog && !noEnv && !unavailable && (
              <div className="cell-catalog-filters">
                <div className="cell-kind-pills" role="group" aria-label="Cell type filter">
                  <button
                    type="button"
                    className={`cell-kind-pill${kindFilter === 'all' ? ' active' : ''}`}
                    onClick={() => p.onKindFilter('all')}
                  >
                    All ({catalog.total.toLocaleString()})
                  </button>
                  <button
                    type="button"
                    className={`cell-kind-pill${kindFilter === 'interior' ? ' active' : ''}`}
                    onClick={() => p.onKindFilter('interior')}
                  >
                    Interiors ({catalog.totalInteriors.toLocaleString()})
                  </button>
                  <button
                    type="button"
                    className={`cell-kind-pill${kindFilter === 'exterior' ? ' active' : ''}`}
                    onClick={() => p.onKindFilter('exterior')}
                  >
                    Exteriors ({catalog.totalExteriors.toLocaleString()})
                  </button>
                </div>

                <div className="cell-filter-selects">
                  <select
                    aria-label="Filter by worldspace"
                    value={worldspaceFilter}
                    onChange={e => p.onWorldspaceFilter(e.target.value)}
                    disabled={kindFilter === 'interior'}
                  >
                    <option value="">All worldspaces ({catalog.worldspaces.length})</option>
                    {catalog.worldspaces.map(w => (
                      <option key={w.formKey} value={w.formKey}>
                        {(w.editorId || w.name || w.formKey)} ({w.cellCount.toLocaleString()})
                      </option>
                    ))}
                  </select>

                  <select
                    aria-label="Filter by plugin"
                    value={pluginFilter}
                    onChange={e => p.onPluginFilter(e.target.value)}
                  >
                    <option value="">All plugins ({catalog.plugins.length})</option>
                    {catalog.plugins.map(pl => (
                      <option key={pl} value={pl}>{pl}</option>
                    ))}
                  </select>

                  <select
                    aria-label="Sort cells"
                    value={sortBy}
                    onChange={e => p.onSortBy(e.target.value as CellSortBy)}
                  >
                    <option value="relevance">Sort: Best match</option>
                    <option value="editorId">Sort: EditorID</option>
                    <option value="name">Sort: Name</option>
                    <option value="worldspace">Sort: Worldspace</option>
                    <option value="grid">Sort: Grid X,Y</option>
                    <option value="plugin">Sort: Plugin</option>
                    <option value="formKey">Sort: FormKey</option>
                  </select>
                </div>

                {catalog.groups.length > 0 && !searchActive && (
                  <div className="cell-view-toggle" role="group" aria-label="Browser view mode">
                    <button
                      type="button"
                      className={`cell-kind-pill${viewMode === 'tree' ? ' active' : ''}`}
                      onClick={() => setViewMode('tree')}
                      title="Group by Worldspace and Parent Cell / Location (Creation Kit style)"
                    >
                      <FolderTree size={11} /> Grouped tree
                    </button>
                    <button
                      type="button"
                      className={`cell-kind-pill${viewMode === 'flat' ? ' active' : ''}`}
                      onClick={() => setViewMode('flat')}
                      title="Flat list of all matching cells"
                    >
                      <List size={11} /> Flat list
                    </button>
                  </div>
                )}
              </div>
            )}

            <div
              className="cell-catalog-list"
              onScroll={handleScroll}
              onContextMenu={p.onCellMenu && !noEnv && !unavailable ? e => {
                e.preventDefault();
                p.onCellMenu?.(null, e.clientX, e.clientY);
              } : undefined}
            >
              {noEnv || unavailable ? (
                <div className="cell-suggest-empty">
                  {unavailable ? 'Cell bridge unavailable.' : 'Load a modlist to browse cells.'}
                </div>
              ) : catalog.items === null ? (
                <div className="cell-suggest-empty">Loading…</div>
              ) : catalog.items.length === 0 && worldTreeNodes.length === 0 ? (
                <div className="cell-suggest-empty">No matching cells.</div>
              ) : showTree ? (
                <div className="cell-tree">
                  {worldTreeNodes.map(worldNode => {
                    const worldExpanded = worldspaceFilter !== '' || expandedWorlds.has(worldNode.id);
                    return (
                      <div key={worldNode.id} className="cell-tree-world">
                        <button
                          type="button"
                          className="cell-tree-world-row"
                          onClick={() => toggleWorld(worldNode.id)}
                          aria-expanded={worldExpanded}
                        >
                          {worldExpanded ? <ChevronDown size={13} /> : <ChevronRight size={13} />}
                          {worldNode.interior ? <Home size={13} className="cell-tree-icon interior" /> : <Globe size={13} className="cell-tree-icon exterior" />}
                          <span className="cell-tree-label">{worldNode.label}</span>
                          <span className="cell-tree-sub">{worldNode.sublabel}</span>
                          <span className="cell-tree-count">{worldNode.cellCount.toLocaleString()}</span>
                        </button>

                        {worldExpanded && (
                          <div className="cell-tree-groups">
                            {worldNode.groups.map(group => {
                              const gKey = groupKeyOf(group);
                              const groupExpanded = expandedGroups.has(gKey);
                              const cached = groupCache[gKey];
                              const inline = loadedItemsByGroup.get(gKey);
                              const childItems = cached ? cached.items : (inline ?? []);
                              const childTotal = cached ? cached.filtered : group.cellCount;
                              return (
                                <div key={gKey} className="cell-tree-group">
                                  <button
                                    type="button"
                                    className="cell-tree-group-row"
                                    onClick={() => toggleGroup(group)}
                                    aria-expanded={groupExpanded}
                                  >
                                    {groupExpanded ? <ChevronDown size={12} /> : <ChevronRight size={12} />}
                                    <MapPin size={12} className="cell-tree-icon group" />
                                    <span className="cell-tree-group-name">{group.name}</span>
                                    <span className="cell-tree-count">{group.cellCount.toLocaleString()}</span>
                                  </button>

                                  {groupExpanded && (
                                    <div className="cell-tree-leaves">
                                      {cached?.loading && childItems.length === 0 ? (
                                        <div className="cell-suggest-empty">Loading cells…</div>
                                      ) : cached?.error && childItems.length === 0 ? (
                                        <div className="cell-suggest-empty">
                                          Could not load group: {cached.error}{' '}
                                          <button type="button" className="papyrus-copy" onClick={() => loadGroupSlice(group, 0)}>
                                            Retry
                                          </button>
                                        </div>
                                      ) : childItems.length === 0 ? (
                                        <div className="cell-suggest-empty">No cells in this group.</div>
                                      ) : (
                                        <>
                                          {childItems.map((item, idx) => renderCellRow(item, `${gKey}:${item.formKey}:${idx}`, true))}
                                          {childItems.length < childTotal && (
                                            <div className="cell-catalog-more">
                                              {cached?.error && (
                                                <div className="cell-suggest-empty">Could not load more cells: {cached.error}</div>
                                              )}
                                              <button
                                                type="button"
                                                className="papyrus-copy"
                                                onClick={() => loadGroupSlice(group, childItems.length)}
                                                disabled={cached?.loading}
                                              >
                                                {cached?.loading
                                                  ? 'Loading…'
                                                  : `Showing ${childItems.length.toLocaleString()} of ${childTotal.toLocaleString()} · Load more`}
                                              </button>
                                            </div>
                                          )}
                                        </>
                                      )}
                                    </div>
                                  )}
                                </div>
                              );
                            })}
                          </div>
                        )}
                      </div>
                    );
                  })}
                </div>
              ) : (
                <>
                  {catalog.items.map((item, i) => renderCellRow(item, `${item.formKey}:${i}`, false, i === highlight))}
                  {catalog.hasMore && (
                    <div className="cell-catalog-more">
                      <button
                        type="button"
                        className="papyrus-copy"
                        onClick={catalog.loadMore}
                        disabled={catalog.loadingMore}
                      >
                        {catalog.loadingMore
                          ? 'Loading more cells…'
                          : `Showing ${catalog.items.length.toLocaleString()} of ${catalog.filtered.toLocaleString()} · Load more`}
                      </button>
                    </div>
                  )}
                </>
              )}
            </div>
          </div>

          <button
            className="papyrus-run cell-load-btn"
            onClick={() => p.onLoad()}
            disabled={busy || unavailable || noEnv || !cellId.trim()}
          >
            <Play size={14} /> {busy ? 'Loading…' : 'Load Cell'}
          </button>
        </div>
      )}
    </div>
  );
}
