import type { UIEvent } from 'react';
import type { CellGroupSummary, CellListItem } from '../../core/backend';
import type { CellBrowserPaneProps, GroupCacheEntry, WorldTreeNode } from './cellBrowserModel';
import CellBrowserRow from './CellBrowserRow';
import CellBrowserTree from './CellBrowserTree';

export interface CellBrowserCatalogListProps {
  p: CellBrowserPaneProps;
  showTree: boolean;
  highlight: number;
  handleScroll: (event: UIEvent<HTMLDivElement>) => void;
  expandedWorlds: Set<string>;
  expandedGroups: Set<string>;
  groupCache: Record<string, GroupCacheEntry>;
  loadedItemsByGroup: Map<string, CellListItem[]>;
  worldTreeNodes: WorldTreeNode[];
  toggleWorld: (worldId: string) => void;
  toggleGroup: (group: CellGroupSummary) => void;
  loadGroupSlice: (group: CellGroupSummary, offset: number) => void;
}

export default function CellBrowserCatalogList(props: CellBrowserCatalogListProps) {
  const { p, showTree } = props;
  const { catalog } = p;
  return (
    <div
      className="cell-catalog-list"
      onScroll={props.handleScroll}
      onContextMenu={p.onCellMenu && !p.noEnv && !p.unavailable ? e => {
        e.preventDefault();
        p.onCellMenu?.(null, e.clientX, e.clientY);
      } : undefined}
    >
      {p.noEnv || p.unavailable ? (
        <div className="cell-suggest-empty">
          {p.unavailable ? 'Cell bridge unavailable.' : 'Load a modlist to browse cells.'}
        </div>
      ) : catalog.items === null ? (
        <div className="cell-suggest-empty">Loading…</div>
      ) : catalog.items.length === 0 && props.worldTreeNodes.length === 0 ? (
        <div className="cell-suggest-empty">No matching cells.</div>
      ) : showTree ? (
        <CellBrowserTree
          nodes={props.worldTreeNodes}
          worldspaceFilter={p.worldspaceFilter}
          expandedWorlds={props.expandedWorlds}
          expandedGroups={props.expandedGroups}
          groupCache={props.groupCache}
          loadedItemsByGroup={props.loadedItemsByGroup}
          activeCellFormKey={p.activeCellFormKey}
          hasCatalog={catalog.hasCatalog}
          onPickItem={p.onPickItem}
          onCellMenu={p.onCellMenu}
          onToggleWorld={props.toggleWorld}
          onToggleGroup={props.toggleGroup}
          onLoadGroupSlice={props.loadGroupSlice}
        />
      ) : (
        <>
          {catalog.items.map((item, i) => (
            <CellBrowserRow
              key={`${item.formKey}:${i}`}
              item={item}
              nested={false}
              highlighted={i === props.highlight}
              activeCellFormKey={p.activeCellFormKey}
              hasCatalog={catalog.hasCatalog}
              onPickItem={p.onPickItem}
              onCellMenu={p.onCellMenu}
            />
          ))}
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
  );
}
