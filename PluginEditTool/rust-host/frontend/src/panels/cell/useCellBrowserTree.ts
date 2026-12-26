import { useMemo, useRef, useState } from 'react';
import type { CellGroupSummary } from '../../core/backend';
import type { CellCatalogState } from './useCellCatalog';
import { errorText } from '../../core/errors';
import {
  INTERIORS_NODE_ID, NO_GROUP_ENTRIES, buildWorldTreeNodes, groupItemsByKey, groupKeyOf, withEntry,
  type CellBrowserViewMode, type GroupCache, type GroupCacheEntry,
} from './cellBrowserModel';

export function useCellBrowserTree(catalog: CellCatalogState, cacheScope: string) {
  const [viewMode, setViewMode] = useState<CellBrowserViewMode>('tree');
  const [expandedWorlds, setExpandedWorlds] = useState<Set<string>>(() => new Set([INTERIORS_NODE_ID]));
  const [expandedGroups, setExpandedGroups] = useState<Set<string>>(() => new Set());
  const [cacheState, setGroupCache] = useState<GroupCache>({ scope: cacheScope, entries: {} });
  const groupCache = cacheState.scope === cacheScope ? cacheState.entries : NO_GROUP_ENTRIES;
  const groupSeqRef = useRef(0);

  const worldTreeNodes = useMemo(
    () => buildWorldTreeNodes(catalog.groups, catalog.worldspaces),
    [catalog.groups, catalog.worldspaces],
  );
  const loadedItemsByGroup = useMemo(() => groupItemsByKey(catalog.items), [catalog.items]);

  const toggleWorld = (worldId: string) => {
    setExpandedWorlds(prev => {
      const next = new Set(prev);
      if (next.has(worldId)) next.delete(worldId);
      else next.add(worldId);
      return next;
    });
  };

  const loadGroupSlice = (group: CellGroupSummary, offset: number) => {
    const key = groupKeyOf(group);
    const requestScope = cacheScope;
    const seq = ++groupSeqRef.current;
    setGroupCache(prev => withEntry(prev, requestScope, key, current => ({
      items: offset > 0 ? (current?.items ?? []) : [],
      filtered: current?.filtered ?? group.cellCount,
      loading: true,
      seq,
    })));
    const settle = (entry: (current: GroupCacheEntry) => GroupCacheEntry) => {
      setGroupCache(prev => {
        const current = prev.scope === requestScope ? prev.entries[key] : undefined;
        return current?.seq === seq ? withEntry(prev, requestScope, key, () => entry(current)) : prev;
      });
    };
    void catalog.fetchGroupCells(group, offset).then(res => {
      settle(current => ({
        items: [...(offset > 0 ? current.items : []), ...res.items],
        filtered: res.filtered,
        loading: false,
        seq,
      }));
    }).catch(e => {
      settle(current => ({ ...current, loading: false, error: errorText(e) }));
    });
  };

  const toggleGroup = (group: CellGroupSummary) => {
    const key = groupKeyOf(group);
    const willOpen = !expandedGroups.has(key);
    setExpandedGroups(prev => {
      const next = new Set(prev);
      if (willOpen) next.add(key);
      else next.delete(key);
      return next;
    });
    if (willOpen && !groupCache[key]) {
      const inline = loadedItemsByGroup.get(key);
      if (inline && inline.length >= group.cellCount) {
        setGroupCache(prev => withEntry(prev, cacheScope, key, () => (
          { items: inline, filtered: inline.length, loading: false }
        )));
      } else {
        loadGroupSlice(group, 0);
      }
    }
  };

  return {
    viewMode,
    setViewMode,
    expandedWorlds,
    expandedGroups,
    groupCache,
    loadedItemsByGroup,
    worldTreeNodes,
    toggleWorld,
    toggleGroup,
    loadGroupSlice,
  };
}
