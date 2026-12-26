import { Play, Search } from 'lucide-react';
import type { KeyboardEvent } from 'react';
import type { CellBrowserViewMode } from './cellBrowserModel';
import { CellBrowserFilterBar } from './CellBrowserFilters';
import CellBrowserCatalogList, { type CellBrowserCatalogListProps } from './CellBrowserCatalogList';

export interface CellBrowserCatalogPaneProps extends CellBrowserCatalogListProps {
  handleSearchKey: (event: KeyboardEvent<HTMLInputElement>) => void;
  viewMode: CellBrowserViewMode;
  setViewMode: (mode: CellBrowserViewMode) => void;
  searchActive: boolean;
}

export default function CellBrowserCatalogPane(props: CellBrowserCatalogPaneProps) {
  const { p } = props;
  const { catalog } = p;
  const listProps: CellBrowserCatalogListProps = {
    p,
    showTree: props.showTree,
    highlight: props.highlight,
    handleScroll: props.handleScroll,
    expandedWorlds: props.expandedWorlds,
    expandedGroups: props.expandedGroups,
    groupCache: props.groupCache,
    loadedItemsByGroup: props.loadedItemsByGroup,
    worldTreeNodes: props.worldTreeNodes,
    toggleWorld: props.toggleWorld,
    toggleGroup: props.toggleGroup,
    loadGroupSlice: props.loadGroupSlice,
  };
  return (
    <div className="cell-catalog-pane">
      <div className="cell-dropdown cell-catalog-box">
        <div className="cell-dropdown-search">
          <Search size={13} className="cell-search-icon" />
          <input
            value={p.cellId}
            onChange={e => p.onCellId(e.target.value)}
            placeholder={p.noEnv ? 'Load a modlist first…' : 'Search cells, locations (e.g. GunnerPlaza), or X,Y…'}
            disabled={p.unavailable || p.noEnv}
            onKeyDown={props.handleSearchKey}
            aria-label="Search cells"
          />
          {catalog.loading && <span className="cell-dropdown-spinner" title="Updating…" />}
        </div>

        {catalog.hasCatalog && !p.noEnv && !p.unavailable && (
          <CellBrowserFilterBar
            catalog={catalog}
            kindFilter={p.kindFilter}
            onKindFilter={p.onKindFilter}
            worldspaceFilter={p.worldspaceFilter}
            onWorldspaceFilter={p.onWorldspaceFilter}
            pluginFilter={p.pluginFilter}
            onPluginFilter={p.onPluginFilter}
            sortBy={p.sortBy}
            onSortBy={p.onSortBy}
            viewMode={props.viewMode}
            setViewMode={props.setViewMode}
            searchActive={props.searchActive}
          />
        )}

        <CellBrowserCatalogList {...listProps} />
      </div>

      <button
        className="papyrus-run cell-load-btn"
        onClick={() => p.onLoad()}
        disabled={p.busy || p.unavailable || p.noEnv || !p.cellId.trim()}
      >
        <Play size={14} /> {p.busy ? 'Loading…' : 'Load Cell'}
      </button>
    </div>
  );
}
