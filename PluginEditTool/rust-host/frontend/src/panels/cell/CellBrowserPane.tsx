import type { UIEvent } from 'react';
import { CellBrowserModeTabs } from './CellBrowserFilters';
import CellBrowserGridPane from './CellBrowserGridPane';
import CellBrowserCatalogPane from './CellBrowserCatalogPane';
import { useCellBrowserTree } from './useCellBrowserTree';
import { useCellBrowserSearch } from './useCellBrowserSearch';
import {
  cacheScopeOf, isListCurrent, isShowTree, maybeLoadMore, visibleFlatItems, type CellBrowserPaneProps,
} from './cellBrowserModel';

export default function CellBrowserPane(p: CellBrowserPaneProps) {
  const { cellId, catalog, kindFilter, worldspaceFilter, sortBy, pickMode } = p;
  const cacheScope = cacheScopeOf(p);
  const tree = useCellBrowserTree(catalog, cacheScope);
  const searchActive = cellId.trim().length > 0;
  const showTree = isShowTree(catalog, tree.viewMode, searchActive);
  const listCurrent = isListCurrent(catalog, cellId);
  const flatItems = visibleFlatItems(showTree, listCurrent, catalog.items);
  const highlightScope = `${cacheScope}|${kindFilter}|${worldspaceFilter}|${sortBy}|${cellId}`;
  const { highlight, handleSearchKey } = useCellBrowserSearch(
    highlightScope, flatItems, searchActive, sortBy, p.onPickItem, p.onLoad,
  );
  const handleScroll = (event: UIEvent<HTMLDivElement>) => maybeLoadMore(event, showTree, catalog);

  return (
    <div className="cell-browser-root">
      <CellBrowserModeTabs pickMode={pickMode} onPickMode={p.onPickMode} catalog={catalog} />
      {pickMode === 'grid' && <CellBrowserGridPane p={p} />}
      {pickMode === 'cell' && (
        <CellBrowserCatalogPane
          p={p}
          showTree={showTree}
          highlight={highlight}
          handleSearchKey={handleSearchKey}
          handleScroll={handleScroll}
          expandedWorlds={tree.expandedWorlds}
          expandedGroups={tree.expandedGroups}
          groupCache={tree.groupCache}
          loadedItemsByGroup={tree.loadedItemsByGroup}
          worldTreeNodes={tree.worldTreeNodes}
          toggleWorld={tree.toggleWorld}
          toggleGroup={tree.toggleGroup}
          loadGroupSlice={tree.loadGroupSlice}
          viewMode={tree.viewMode}
          setViewMode={tree.setViewMode}
          searchActive={searchActive}
        />
      )}
    </div>
  );
}
