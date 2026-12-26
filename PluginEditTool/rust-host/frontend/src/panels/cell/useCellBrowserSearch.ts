import { useState, type KeyboardEvent } from 'react';
import type { CellListItem, CellSortBy } from '../../core/backend';
import { moveHighlight } from './cellBrowserModel';

export function useCellBrowserSearch(
  highlightScope: string,
  flatItems: CellListItem[],
  searchActive: boolean,
  sortBy: CellSortBy,
  onPickItem: (item: CellListItem) => void,
  onLoad: () => void,
) {
  const [highlightState, setHighlightState] = useState({ scope: '', index: -1 });
  const highlight = highlightState.scope === highlightScope ? highlightState.index : -1;

  const handleSearchKey = (e: KeyboardEvent<HTMLInputElement>) => {
    if ((e.key === 'ArrowDown' || e.key === 'ArrowUp') && flatItems.length > 0) {
      e.preventDefault();
      setHighlightState({ scope: highlightScope, index: moveHighlight(highlight, e.key === 'ArrowDown' ? 1 : -1, flatItems.length) });
      return;
    }
    if (e.key !== 'Enter') return;
    const picked = highlight >= 0 ? flatItems[highlight] : (searchActive && sortBy === 'relevance' ? flatItems[0] : undefined);
    if (picked) onPickItem(picked);
    else onLoad();
  };

  return { highlight, handleSearchKey };
}
