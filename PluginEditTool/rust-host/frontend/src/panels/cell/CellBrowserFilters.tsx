import { FolderTree, List } from 'lucide-react';
import type { CellKindFilter, CellSortBy } from '../../core/backend';
import type { CellCatalogState } from './useCellCatalog';
import { countLabel, type CellBrowserViewMode } from './cellBrowserModel';

interface ModeTabsProps {
  pickMode: 'cell' | 'grid';
  onPickMode: (mode: 'cell' | 'grid') => void;
  catalog: CellCatalogState;
}

export function CellBrowserModeTabs({ pickMode, onPickMode, catalog }: ModeTabsProps) {
  return (
    <div className="cell-mode-tabs">
      <button
        className={`cell-mode-tab${pickMode === 'cell' ? ' active' : ''}`}
        onClick={() => onPickMode('cell')}
      >
        All cells{catalog.hasCatalog && catalog.total > 0 ? ` (${catalog.total.toLocaleString()})` : ''}
      </button>
      <button
        className={`cell-mode-tab${pickMode === 'grid' ? ' active' : ''}`}
        onClick={() => onPickMode('grid')}
        title="Jump to or create an exterior cell by worldspace + grid coordinate"
      >
        Exterior grid
      </button>
    </div>
  );
}

interface FilterBarProps {
  catalog: CellCatalogState;
  kindFilter: CellKindFilter;
  onKindFilter: (kind: CellKindFilter) => void;
  worldspaceFilter: string;
  onWorldspaceFilter: (ws: string) => void;
  pluginFilter: string;
  onPluginFilter: (plugin: string) => void;
  sortBy: CellSortBy;
  onSortBy: (sort: CellSortBy) => void;
  viewMode: CellBrowserViewMode;
  setViewMode: (mode: CellBrowserViewMode) => void;
  searchActive: boolean;
}

export function CellBrowserFilterBar(p: FilterBarProps) {
  const { catalog } = p;
  return (
    <div className="cell-catalog-filters">
      <div className="cell-kind-pills" role="group" aria-label="Cell type filter">
        <button
          type="button"
          className={`cell-kind-pill${p.kindFilter === 'all' ? ' active' : ''}`}
          onClick={() => p.onKindFilter('all')}
        >
          All ({catalog.total.toLocaleString()})
        </button>
        <button
          type="button"
          className={`cell-kind-pill${p.kindFilter === 'interior' ? ' active' : ''}`}
          onClick={() => p.onKindFilter('interior')}
        >
          Interiors ({catalog.totalInteriors.toLocaleString()})
        </button>
        <button
          type="button"
          className={`cell-kind-pill${p.kindFilter === 'exterior' ? ' active' : ''}`}
          onClick={() => p.onKindFilter('exterior')}
        >
          Exteriors ({catalog.totalExteriors.toLocaleString()})
        </button>
      </div>

      <div className="cell-filter-selects">
        <select
          aria-label="Filter by worldspace"
          value={p.worldspaceFilter}
          onChange={e => p.onWorldspaceFilter(e.target.value)}
          disabled={p.kindFilter === 'interior'}
        >
          <option value="">All worldspaces ({catalog.worldspaces.length})</option>
          {catalog.worldspaces.map(w => (
            <option key={w.formKey} value={w.formKey}>
              {(w.editorId || w.name || w.formKey)}{countLabel(w.cellCount ?? 0, catalog.partial)}
            </option>
          ))}
        </select>

        <select
          aria-label="Filter by plugin"
          value={p.pluginFilter}
          onChange={e => p.onPluginFilter(e.target.value)}
        >
          <option value="">All plugins{countLabel(catalog.plugins.length, catalog.partial)}</option>
          {catalog.plugins.map(pl => (
            <option key={pl} value={pl}>{pl}</option>
          ))}
        </select>

        <select
          aria-label="Sort cells"
          value={p.sortBy}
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

      {catalog.groups.length > 0 && !p.searchActive && (
        <div className="cell-view-toggle" role="group" aria-label="Browser view mode">
          <button
            type="button"
            className={`cell-kind-pill${p.viewMode === 'tree' ? ' active' : ''}`}
            onClick={() => p.setViewMode('tree')}
            title="Group by Worldspace and Parent Cell / Location (Creation Kit style)"
          >
            <FolderTree size={11} /> Grouped tree
          </button>
          <button
            type="button"
            className={`cell-kind-pill${p.viewMode === 'flat' ? ' active' : ''}`}
            onClick={() => p.setViewMode('flat')}
            title="Flat list of all matching cells"
          >
            <List size={11} /> Flat list
          </button>
        </div>
      )}
    </div>
  );
}
