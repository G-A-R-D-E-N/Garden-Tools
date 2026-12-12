import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import type { CellListItem, CellSortBy } from '../../core/backend';
import CellBrowserPane from './CellBrowserPane';
import type { CellCatalogState } from './useCellCatalog';

function item(editorId: string, formKey: string): CellListItem {
  return {
    formKey, editorId, name: '', plugin: 'Fallout4.esm', interior: true,
    worldspaceFormKey: null, worldspaceEditorId: '', worldspaceName: '', gridX: null, gridY: null,
  };
}

const items = [
  item('SanctuaryHills', '0000A001:Fallout4.esm'),
  item('SanctuaryHillsLab', '0000A002:Fallout4.esm'),
  item('OldSanctuaryHills', '0000A003:Fallout4.esm'),
];

function catalog(itemsQuery: string, loading = false): CellCatalogState {
  return {
    items, itemsQuery, loading, loadingMore: false, hasCatalog: true,
    total: 3, totalInteriors: 3, totalExteriors: 0, filtered: 3, hasMore: false,
    worldspaces: [], plugins: ['Fallout4.esm'], loadMore: () => {},
    groups: [{ name: 'Sanctuary', locationFormKey: null, worldspaceFormKey: null, interior: true, cellCount: 3 }],
    fetchGroupCells: async () => ({ items: [], filtered: 0 }),
  };
}

function renderPane(cellId: string, sortBy: CellSortBy = 'relevance', listed: CellCatalogState = catalog(cellId)) {
  const onPickItem = vi.fn();
  const onLoad = vi.fn();
  render(
    <CellBrowserPane
      pickMode="cell" onPickMode={() => {}} cellId={cellId} onCellId={() => {}}
      activeCellFormKey={null} catalog={listed} kindFilter="all" onKindFilter={() => {}}
      worldspaceFilter="" onWorldspaceFilter={() => {}} pluginFilter="" onPluginFilter={() => {}}
      sortBy={sortBy} onSortBy={() => {}} worldspace="" onWorldspace={() => {}}
      wsMatches={null} wsLoading={false} gridX="" gridY="" onGridX={() => {}} onGridY={() => {}}
      busy={false} unavailable={false} noEnv={false} onLoad={onLoad} onLoadGrid={() => {}}
      onCreate={() => {}} onPickItem={onPickItem}
    />,
  );
  return { onPickItem, onLoad, input: screen.getByLabelText('Search cells') };
}

afterEach(cleanup);

it('shows a flat list of matches while searching instead of the grouped tree', () => {
  renderPane('sanctuary');
  expect(screen.getByText('SanctuaryHills')).toBeTruthy();
  expect(screen.queryByText('Sanctuary')).toBeNull();
  expect(screen.queryByText(/Grouped tree/)).toBeNull();
});

it('moves the highlight with the arrow keys and loads the highlighted cell on Enter', () => {
  const { input, onPickItem, onLoad } = renderPane('sanctuary');
  fireEvent.keyDown(input, { key: 'ArrowDown' });
  fireEvent.keyDown(input, { key: 'ArrowDown' });
  expect(screen.getByText('SanctuaryHillsLab').closest('.cell-catalog-row')?.className).toContain('highlighted');
  fireEvent.keyDown(input, { key: 'ArrowUp' });
  fireEvent.keyDown(input, { key: 'Enter' });
  expect(onPickItem).toHaveBeenCalledWith(items[0]);
  expect(onLoad).not.toHaveBeenCalled();
});

it('starts the highlight at the last row going up and stops at the ends', () => {
  const { input } = renderPane('sanctuary');
  const highlighted = () => document.querySelector('.cell-catalog-row.highlighted')?.textContent ?? '';
  fireEvent.keyDown(input, { key: 'ArrowUp' });
  expect(highlighted()).toContain('OldSanctuaryHills');
  fireEvent.keyDown(input, { key: 'ArrowDown' });
  expect(highlighted()).toContain('OldSanctuaryHills');
});

it('loads the best match on Enter when nothing is highlighted', () => {
  const { input, onPickItem } = renderPane('sanctuary');
  fireEvent.keyDown(input, { key: 'Enter' });
  expect(onPickItem).toHaveBeenCalledWith(items[0]);
});

it('loads the typed text on Enter when the list is not sorted by best match', () => {
  const { input, onPickItem, onLoad } = renderPane('sanctuary', 'editorId');
  fireEvent.keyDown(input, { key: 'Enter' });
  expect(onPickItem).not.toHaveBeenCalled();
  expect(onLoad).toHaveBeenCalled();
});

it('loads the typed text on Enter while the list still holds the results of an earlier query', () => {
  const { input, onPickItem, onLoad } = renderPane('sanctuaryhillslab', 'relevance', catalog('sanctuary'));
  fireEvent.keyDown(input, { key: 'ArrowDown' });
  fireEvent.keyDown(input, { key: 'Enter' });
  expect(onPickItem).not.toHaveBeenCalled();
  expect(onLoad).toHaveBeenCalled();
});

it('loads the typed text on Enter while the matches are still loading', () => {
  const { input, onPickItem, onLoad } = renderPane('sanctuary', 'relevance', catalog('sanctuary', true));
  fireEvent.keyDown(input, { key: 'Enter' });
  expect(onPickItem).not.toHaveBeenCalled();
  expect(onLoad).toHaveBeenCalled();
});

it('opens the cell menu for a row on right-click and for the list itself on empty space', () => {
  const onCellMenu = vi.fn();
  render(
    <CellBrowserPane
      pickMode="cell" onPickMode={() => {}} cellId="sanctuary" onCellId={() => {}}
      activeCellFormKey={null} catalog={catalog('sanctuary')} kindFilter="all" onKindFilter={() => {}}
      worldspaceFilter="" onWorldspaceFilter={() => {}} pluginFilter="" onPluginFilter={() => {}}
      sortBy="relevance" onSortBy={() => {}} worldspace="" onWorldspace={() => {}}
      wsMatches={null} wsLoading={false} gridX="" gridY="" onGridX={() => {}} onGridY={() => {}}
      busy={false} unavailable={false} noEnv={false} onLoad={() => {}} onLoadGrid={() => {}}
      onCreate={() => {}} onPickItem={() => {}} onCellMenu={onCellMenu}
    />,
  );
  fireEvent.contextMenu(screen.getByText('SanctuaryHillsLab'), { clientX: 40, clientY: 60 });
  expect(onCellMenu).toHaveBeenCalledExactlyOnceWith(items[1], 40, 60);
  const list = document.querySelector('.cell-catalog-list');
  expect(list).toBeTruthy();
  fireEvent.contextMenu(list!, { clientX: 5, clientY: 6 });
  expect(onCellMenu).toHaveBeenLastCalledWith(null, 5, 6);
});
