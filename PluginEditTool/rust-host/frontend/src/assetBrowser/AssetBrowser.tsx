import { useEffect, useState } from 'react';
import type { CellHost } from '../core/backend';
import AssetBrowserView from './AssetBrowserView';
import { DEFAULT_BROWSER_QUERY, type BaseObjectItem, type BrowserQueryState, type BaseObjectSort } from './placement/baseObjects';
import {
  loadColumnPrefs, loadSearchHistory, loadSnapSetting, nextSortState, pushSearchHistory,
  saveColumnPrefs, saveSearchHistory, saveSnapSetting, type BrowserColumn,
} from './browserPrefs';
import { type CategorySelection } from './tiles/categoryTree';
import type { DrawerController } from './drawer/useDrawerState';
import { useBrowserInteractions, type PlaceMode } from './useBrowserInteractions';
import { useBrowserData } from './useBrowserData';
import './AssetBrowser.css';

export type { PlaceMode };

export interface AssetBrowserProps {
  host?: Pick<CellHost, 'ListBaseObjects'>;
  activePlugin?: string;
  drawer: DrawerController;
  onPlace: (items: BaseObjectItem[], mode: PlaceMode) => void;
  onPreview: (item: BaseObjectItem) => void;
  onDragStart?: (count: number) => void;
}

const SEARCH_DEBOUNCE_MS = 250;

export default function AssetBrowser(props: AssetBrowserProps) {
  const { host, activePlugin, drawer, onPlace, onPreview, onDragStart } = props;
  const [text, setText] = useState('');
  const [filters, setFilters] = useState<BrowserQueryState>(DEFAULT_BROWSER_QUERY);
  const [category, setCategory] = useState<CategorySelection>({ kind: 'all' });
  const [columns, setColumns] = useState(() => loadColumnPrefs());
  const [snap, setSnap] = useState<number | null>(() => loadSnapSetting());
  const [history, setHistory] = useState<string[]>(() => loadSearchHistory());
  const [actionError, setActionError] = useState<string | null>(null);

  const data = useBrowserData({ host, filters, category, enabled: drawer.open });
  const actions = useBrowserInteractions({
    items: data.items, drawer, library: data.library, setLibrary: data.setLibrary,
    setActionError, onPlace, onPreview, onDragStart,
  });

  useEffect(() => {
    const timer = setTimeout(() => {
      const term = text.trim();
      setFilters(prev => (prev.text === term ? prev : { ...prev, text: term }));
    }, SEARCH_DEBOUNCE_MS);
    return () => clearTimeout(timer);
  }, [text]);

  useEffect(() => saveColumnPrefs(columns), [columns]);

  const clearSearch = () => {
    setText('');
    setFilters(prev => ({ ...prev, text: '' }));
  };

  const rememberSearch = () => {
    const term = text.trim();
    setFilters(prev => ({ ...prev, text: term }));
    const next = pushSearchHistory(history, term);
    setHistory(next);
    saveSearchHistory(next);
  };

  const pickHistory = (term: string) => {
    setText(term);
    setFilters(prev => ({ ...prev, text: term }));
  };

  const changeSnap = (value: string) => {
    const grid = value === 'off' ? null : Number(value);
    setSnap(grid);
    saveSnapSetting(grid);
  };

  const onSort = (column: BaseObjectSort) => setFilters(prev => ({ ...prev, ...nextSortState(prev, column) }));

  const onResize = (column: BrowserColumn, width: number) => {
    setColumns(prev => ({ ...prev, [column]: { ...prev[column], width } }));
  };

  const selectCategory = (next: CategorySelection) => {
    setCategory(next);
    actions.clearSelection();
    if (next.kind === 'all') {
      setFilters(prev => (prev.type === '' ? prev : { ...prev, type: '' }));
    } else if (next.kind === 'type') {
      const signature = next.signature;
      setFilters(prev => (prev.type === signature ? prev : { ...prev, type: signature }));
    } else if (next.kind === 'folder' || next.kind === 'plugin') {
      const signature = next.signature;
      setFilters(prev => (prev.type === signature ? prev : { ...prev, type: signature }));
    }
  };

  return (
    <AssetBrowserView
      host={host} activePlugin={activePlugin} drawer={drawer} onPlace={onPlace} onPreview={onPreview} onDragStart={onDragStart}
      text={text} onText={setText} filters={filters} setFilters={setFilters} category={category} columns={columns} snap={snap}
      history={history} actionError={actionError} data={data} actions={actions} onClearSearch={clearSearch} onRememberSearch={rememberSearch}
      onPickHistory={pickHistory} onChangeSnap={changeSnap} onSort={onSort} onResize={onResize} onSelectCategory={selectCategory}
    />
  );
}
