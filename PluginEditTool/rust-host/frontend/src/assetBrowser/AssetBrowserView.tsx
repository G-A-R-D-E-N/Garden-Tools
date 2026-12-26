import type { Dispatch, SetStateAction } from 'react';
import { getCell, type CellHost } from '../core/backend';
import AssetBrowserMenu from './AssetBrowserMenu';
import AssetBrowserTable from './AssetBrowserTable';
import CategoryTree from './tiles/CategoryTreeView';
import DetailPane from './tiles/DetailPane';
import DrawerToolbar from './drawer/DrawerToolbar';
import TileGrid from './tiles/TileGrid';
import type { BaseObjectItem, BaseObjectSort, BrowserQueryState } from './placement/baseObjects';
import type { BrowserColumn, ColumnPrefs } from './browserPrefs';
import type { CategorySelection } from './tiles/categoryTree';
import type { DrawerController } from './drawer/useDrawerState';
import type { BrowserData } from './useBrowserData';
import type { PlaceMode, useBrowserInteractions } from './useBrowserInteractions';
import { SCAN_CAP } from './preview/useListingScan';
import { INDEXING_MESSAGE } from './tableModel';

type BrowserActions = ReturnType<typeof useBrowserInteractions>;

export interface AssetBrowserViewProps {
  host?: Pick<CellHost, 'ListBaseObjects'>;
  activePlugin?: string;
  drawer: DrawerController;
  onPlace: (items: BaseObjectItem[], mode: PlaceMode) => void;
  onPreview: (item: BaseObjectItem) => void;
  onDragStart?: (count: number) => void;
  text: string;
  onText: (text: string) => void;
  filters: BrowserQueryState;
  setFilters: Dispatch<SetStateAction<BrowserQueryState>>;
  category: CategorySelection;
  columns: ColumnPrefs;
  snap: number | null;
  history: string[];
  actionError: string | null;
  data: BrowserData;
  actions: BrowserActions;
  onClearSearch: () => void;
  onRememberSearch: () => void;
  onPickHistory: (term: string) => void;
  onChangeSnap: (value: string) => void;
  onSort: (column: BaseObjectSort) => void;
  onResize: (column: BrowserColumn, width: number) => void;
  onSelectCategory: (next: CategorySelection) => void;
}

interface ViewFlags {
  bridgeMissing: boolean;
  isLibrary: boolean;
  loading: boolean;
  shownError: string | null;
  failed: boolean;
  retryable: boolean;
  total: number;
}

function computeFlags(p: AssetBrowserViewProps): ViewFlags {
  const { scan, items, catalogError } = p.data;
  const bridgeMissing = !(p.host ?? getCell());
  const isLibrary = p.category.kind === 'favourites' || p.category.kind === 'recent';
  const loading = !bridgeMissing && !isLibrary && scan.loading;
  const shownError = bridgeMissing ? 'Cell bridge not available.' : p.actionError ?? scan.error ?? catalogError;
  const failed = !bridgeMissing && scan.error !== null;
  const retryable = failed && !p.actionError;
  const total = isLibrary ? items.length : scan.total;
  return { bridgeMissing, isLibrary, loading, shownError, failed, retryable, total };
}

function statusText(failed: boolean, loading: boolean, itemCount: number, total: number, capped: boolean): string {
  if (failed) return 'Scan failed';
  if (loading) return itemCount === 0 ? INDEXING_MESSAGE : 'Loading\u2026';
  return `${itemCount} of ${total} objects${capped ? ` (first ${SCAN_CAP} loaded)` : ''}`;
}

function AssetBrowserBody(props: AssetBrowserViewProps) {
  const { prefs } = props.drawer;
  const flags = computeFlags(props);
  const {
    activeItem, copy, favourite, moveActive, onGridKey, onRowClick, onRowContext,
    onRowDragEnd, onRowDragStart, place, selectedKeys, selection, toggleFavouriteItem,
  } = props.actions;
  return (
    <div className="ab-body">
      {prefs.treeOpen && (
        <nav className="ab-tree-pane" aria-label="Object categories">
          <CategoryTree nodes={props.data.tree} selection={props.category} onSelect={props.onSelectCategory} />
        </nav>
      )}
      {prefs.view === 'list' ? (
        <AssetBrowserTable
          items={props.data.items}
          total={flags.total}
          loading={flags.loading}
          failed={flags.failed}
          columns={props.columns}
          sortBy={props.filters.sortBy}
          sortDir={props.filters.sortDir}
          selectedKeys={selectedKeys}
          activeKey={selection.anchor}
          onSort={props.onSort}
          onResize={props.onResize}
          onRowClick={onRowClick}
          onRowContext={onRowContext}
          onRowDragStart={onRowDragStart}
          onRowDragEnd={onRowDragEnd}
          onKeyDown={onGridKey}
        />
      ) : (
        <TileGrid
          items={props.data.items}
          tileSize={prefs.tileSize}
          loading={flags.loading}
          failed={flags.failed}
          selectedKeys={selectedKeys}
          activeKey={selection.anchor}
          onRowClick={onRowClick}
          onRowContext={onRowContext}
          onRowDragStart={onRowDragStart}
          onRowDragEnd={onRowDragEnd}
          onNavigate={moveActive}
          onKeyDown={onGridKey}
        />
      )}
      <DetailPane
        item={activeItem}
        favourite={favourite(activeItem)}
        collapsed={!prefs.detailOpen}
        onToggleCollapsed={() => props.drawer.setDetailOpen(!prefs.detailOpen)}
        onPlace={item => place([item], 'viewCentre')}
        onCopyKeys={item => copy([item.formKey])}
        onToggleFavourite={toggleFavouriteItem}
      />
    </div>
  );
}

export default function AssetBrowserView(props: AssetBrowserViewProps) {
  const { drawer } = props;
  const { prefs } = drawer;
  const flags = computeFlags(props);
  const status = statusText(flags.failed, flags.loading, props.data.items.length, flags.total, props.data.scan.capped);
  const { menu, menuItems, runMenu, closeMenu, selectedItems } = props.actions;
  return (
    <div className="ab-root">
      <DrawerToolbar
        filters={props.filters}
        setFilters={props.setFilters}
        text={props.text}
        onText={props.onText}
        onClearSearch={props.onClearSearch}
        onRememberSearch={props.onRememberSearch}
        history={props.history}
        onPickHistory={props.onPickHistory}
        searchFocusToken={drawer.searchToken}
        activePlugin={props.activePlugin}
        snap={props.snap}
        onSnap={props.onChangeSnap}
        tileSize={prefs.tileSize}
        onTileSize={drawer.setTileSize}
        view={prefs.view}
        onView={drawer.setView}
      />

      <AssetBrowserBody {...props} />

      <div className="ab-footer">
        <span className="ab-status">{status}</span>
        <button type="button" className="ab-more" aria-pressed={prefs.treeOpen} onClick={() => drawer.setTreeOpen(!prefs.treeOpen)}>
          {prefs.treeOpen ? 'Hide categories' : 'Show categories'}
        </button>
      </div>

      {flags.shownError && (
        <div role="alert" className="ab-error">
          {flags.shownError}
          {flags.retryable && <button type="button" className="ab-more" onClick={props.data.scan.retry}>Retry</button>}
        </div>
      )}

      {menu && selectedItems.length > 0 && (
        <AssetBrowserMenu
          x={menu.x}
          y={menu.y}
          entries={menuItems}
          onAction={runMenu}
          onClose={closeMenu}
        />
      )}
    </div>
  );
}
