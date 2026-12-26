import { ChevronDown, ChevronRight, Globe, Home, MapPin } from 'lucide-react';
import type { CellGroupSummary, CellListItem } from '../../core/backend';
import { groupKeyOf, type GroupCacheEntry, type WorldTreeNode } from './cellBrowserModel';
import CellBrowserRow from './CellBrowserRow';

export interface CellBrowserTreeProps {
  nodes: WorldTreeNode[];
  worldspaceFilter: string;
  expandedWorlds: Set<string>;
  expandedGroups: Set<string>;
  groupCache: Record<string, GroupCacheEntry>;
  loadedItemsByGroup: Map<string, CellListItem[]>;
  activeCellFormKey: string | null;
  hasCatalog: boolean;
  onPickItem: (item: CellListItem) => void;
  onCellMenu?: (item: CellListItem | null, x: number, y: number) => void;
  onToggleWorld: (worldId: string) => void;
  onToggleGroup: (group: CellGroupSummary) => void;
  onLoadGroupSlice: (group: CellGroupSummary, offset: number) => void;
}

function CellBrowserGroup({ p, group }: { p: CellBrowserTreeProps; group: CellGroupSummary }) {
  const gKey = groupKeyOf(group);
  const groupExpanded = p.expandedGroups.has(gKey);
  const cached = p.groupCache[gKey];
  const inline = p.loadedItemsByGroup.get(gKey);
  const childItems = cached ? cached.items : (inline ?? []);
  const childTotal = cached ? cached.filtered : group.cellCount;
  return (
    <div className="cell-tree-group">
      <button
        type="button"
        className="cell-tree-group-row"
        onClick={() => p.onToggleGroup(group)}
        aria-expanded={groupExpanded}
      >
        {groupExpanded ? <ChevronDown size={12} /> : <ChevronRight size={12} />}
        <MapPin size={12} className="cell-tree-icon group" />
        <span className="cell-tree-group-name">{group.name}</span>
        <span className="cell-tree-count">{(group.cellCount ?? 0).toLocaleString()}</span>
      </button>

      {groupExpanded && (
        <div className="cell-tree-leaves">
          {cached?.loading && childItems.length === 0 ? (
            <div className="cell-suggest-empty">Loading cells…</div>
          ) : cached?.error && childItems.length === 0 ? (
            <div className="cell-suggest-empty">
              Could not load group: {cached.error}{' '}
              <button type="button" className="papyrus-copy" onClick={() => p.onLoadGroupSlice(group, 0)}>
                Retry
              </button>
            </div>
          ) : childItems.length === 0 ? (
            <div className="cell-suggest-empty">No cells in this group.</div>
          ) : (
            <>
              {childItems.map((item, idx) => (
                <CellBrowserRow
                  key={`${gKey}:${item.formKey}:${idx}`}
                  item={item}
                  nested
                  activeCellFormKey={p.activeCellFormKey}
                  hasCatalog={p.hasCatalog}
                  onPickItem={p.onPickItem}
                  onCellMenu={p.onCellMenu}
                />
              ))}
              {childItems.length < childTotal && (
                <div className="cell-catalog-more">
                  {cached?.error && (
                    <div className="cell-suggest-empty">Could not load more cells: {cached.error}</div>
                  )}
                  <button
                    type="button"
                    className="papyrus-copy"
                    onClick={() => p.onLoadGroupSlice(group, childItems.length)}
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
}

function CellBrowserWorld({ p, node }: { p: CellBrowserTreeProps; node: WorldTreeNode }) {
  const expanded = p.worldspaceFilter !== '' || p.expandedWorlds.has(node.id);
  return (
    <div className="cell-tree-world">
      <button
        type="button"
        className="cell-tree-world-row"
        onClick={() => p.onToggleWorld(node.id)}
        aria-expanded={expanded}
      >
        {expanded ? <ChevronDown size={13} /> : <ChevronRight size={13} />}
        {node.interior ? <Home size={13} className="cell-tree-icon interior" /> : <Globe size={13} className="cell-tree-icon exterior" />}
        <span className="cell-tree-label">{node.label}</span>
        <span className="cell-tree-sub">{node.sublabel}</span>
        <span className="cell-tree-count">{(node.cellCount ?? 0).toLocaleString()}</span>
      </button>

      {expanded && (
        <div className="cell-tree-groups">
          {node.groups.map(group => (
            <CellBrowserGroup key={groupKeyOf(group)} p={p} group={group} />
          ))}
        </div>
      )}
    </div>
  );
}

export default function CellBrowserTree(p: CellBrowserTreeProps) {
  return (
    <div className="cell-tree">
      {p.nodes.map(worldNode => (
        <CellBrowserWorld key={worldNode.id} p={p} node={worldNode} />
      ))}
    </div>
  );
}
