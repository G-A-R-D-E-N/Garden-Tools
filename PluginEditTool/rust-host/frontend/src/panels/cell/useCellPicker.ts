import { useEffect, useState } from 'react';
import type { CellHost, CellKindFilter, CellSortBy } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { CellListMenuTarget } from './CellPanelViews';
import { useCellCatalog, useWorldspaceSearch } from './cellPanelHooks';
import { LS, setLS } from './cellStorage';

function usePluginCount(cell: CellHost | undefined, setStatus: (status: string) => void) {
  const [pluginCount, setPluginCount] = useState<number | null>(null);
  const checkPlugins = () => cell?.GetPlugins()
    .then(raw => {
      const list = JSON.parse(raw) as string[];
      setPluginCount(Array.isArray(list) ? list.length : 0);
    })
    .catch(e => { setPluginCount(0); setStatus('Could not list plugins: ' + errorText(e)); });

  useEffect(() => { checkPlugins(); }, []);
  useEffect(() => {
    const onFocus = () => checkPlugins();
    window.addEventListener('focus', onFocus);
    return () => window.removeEventListener('focus', onFocus);
  }, []);
  return pluginCount;
}

export function useCellPicker(cell: CellHost | undefined, setStatus: (status: string) => void) {
  const [cellMenu, setCellMenu] = useState<CellListMenuTarget | null>(null);
  const [catalogToken, setCatalogToken] = useState(0);
  const [cellId, setCellId] = useState(() => LS('cellId', ''));
  const [kindFilter, setKindFilter] = useState<CellKindFilter>('all');
  const [worldspaceFilter, setWorldspaceFilter] = useState('');
  const [pluginFilter, setPluginFilter] = useState('');
  const [sortBy, setSortBy] = useState<CellSortBy>('relevance');
  const noEnv = usePluginCount(cell, setStatus) === 0;

  const catalog = useCellCatalog(
    cell,
    noEnv,
    cellId,
    kindFilter,
    kindFilter === 'interior' ? '' : worldspaceFilter,
    pluginFilter,
    sortBy,
    setStatus,
    catalogToken,
  );

  const [pickMode, setPickMode] = useState<'cell' | 'grid'>(() => (LS('pickMode', 'cell') === 'grid' ? 'grid' : 'cell'));
  const [worldspace, setWorldspace] = useState(() => LS('worldspace', ''));
  const [gridX, setGridX] = useState(() => LS('gridX', '0'));
  const [gridY, setGridY] = useState(() => LS('gridY', '0'));
  const search = useWorldspaceSearch(cell, !noEnv && pickMode === 'grid', worldspace, setStatus);

  const choosePickMode = (mode: 'cell' | 'grid') => {
    setPickMode(mode);
    setLS('pickMode', mode);
  };
  const refreshCatalog = () => setCatalogToken(token => token + 1);

  return {
    cellMenu, setCellMenu, catalogToken, refreshCatalog, cellId, setCellId, kindFilter, setKindFilter,
    worldspaceFilter, setWorldspaceFilter, pluginFilter, setPluginFilter, sortBy, setSortBy, noEnv, catalog,
    pickMode, choosePickMode, worldspace, setWorldspace, gridX, setGridX, gridY, setGridY,
    wsMatches: search.matches, wsLoading: !noEnv && !!cell && pickMode === 'grid' && search.loading,
  };
}

export type CellPicker = ReturnType<typeof useCellPicker>;
