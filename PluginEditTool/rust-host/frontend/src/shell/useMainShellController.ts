import { useState, useEffect, useLayoutEffect, useRef, useCallback } from 'react';
import { emitPluginChanged } from '../panels/plugin/pluginChangedBus';
import { jumpToRecordTarget } from '../panels/record/inspectorBus';
import { setOpenRecordContext } from '../assistant/openRecordContext';
import { useHkxClipRequests } from '../Editors/animation/idlePreview';
import type { RecordsWorkspaceProps } from './RecordsWorkspace';
import { useRecordOpening } from './useRecordOpening';
import { useRecordNav } from './useRecordNav';
import { recordTabId, type OpenRecordItem } from './recordsWorkspaceTypes';
import { useEnvironment } from './useEnvironment';
import { useConflictBatch } from './useConflictBatch';
import { useHostMessageBridge, useShellLayout, useStartupChecks } from './useShellBridge';
import { useShellSearch } from './useShellSearch';
import { useShellTour } from './useShellTour';
import { useShellActions } from './useShellActions';
import { useMainShellState } from './useMainShellState';

const sameTab = (r: OpenRecordItem, formKey: string, plugin: string) =>
  r.matrix?.FormKey === formKey && r.plugin.toLowerCase() === plugin.toLowerCase();

export function useMainShellController() {
  const s = useMainShellState();
  const startup = useStartupChecks();
  const layout = useShellLayout();
  const env = useEnvironment({ setErrorStr: s.setErrorStr, setProgress: s.setProgress, setStatus: s.setStatus });
  const rec = useRecordOpening(s.setErrorStr, env.envLoads);

  const openInRecords = <A extends unknown[], R>(fn: (...args: A) => R) => (...args: A): R => {
    s.ensureTabActive('records');
    return fn(...args);
  };
  const openRecordInView = openInRecords(rec.openRecordInView);
  const openHit = openInRecords(rec.openHit);
  const openByFormKey = openInRecords(rec.openByFormKey);

  const recordNav = useRecordNav({
    current: rec.openRecord ? { formKey: rec.openRecord.matrix.FormKey, title: rec.openRecord.title, plugin: rec.openRecord.plugin } : null,
    hasTab: (formKey, plugin) => rec.openRecords.some(r => sameTab(r, formKey, plugin)),
    selectTab: (formKey, plugin) => {
      const tab = rec.openRecords.find(r => sameTab(r, formKey, plugin));
      s.ensureTabActive('records');
      rec.selectRecordTab(tab ? recordTabId(tab) : formKey);
    },
    openByFormKey,
    session: env.envLoads,
    closedByLoad: rec.closedByLoad,
    loadedPlugins: env.loadOrderSummary?.Plugins ?? null,
    profile: env.mo2Status?.profile,
    notify: s.setStatus,
    fail: s.setErrorStr,
  });

  const conflict = useConflictBatch({
    activeTab: s.activeView === 'records' ? 'explorer' : s.activeView,
    treeMode: s.treeMode,
    setStatus: s.setStatus,
    setErrorStr: s.setErrorStr,
  });

  const loadOrderKey = env.loadOrderSummary ? JSON.stringify(env.loadOrderSummary) : '';
  const [prevLoadOrderKey, setPrevLoadOrderKey] = useState(loadOrderKey);
  if (prevLoadOrderKey !== loadOrderKey) {
    setPrevLoadOrderKey(loadOrderKey);
    if (prevLoadOrderKey) { conflict.setConflicts(null); conflict.clearConflictSelection(); }
  }

  const openRecordRef = useRef(rec.openRecord);
  const reloadMatrixRef = useRef<() => Promise<void>>(async () => {});
  const reconnectRef = useRef<() => void>(() => {});
  const openByFormKeyRef = useRef<(formKey: string, pluginName: string) => Promise<unknown>>(async () => {});
  useLayoutEffect(() => { openRecordRef.current = rec.openRecord; });

  const bridge = useHostMessageBridge({
    setStatus: s.setStatus, setProgress: s.setProgress, setErrorStr: s.setErrorStr, setRecordTab: s.setRecordTab,
    openRecordRef, reloadMatrixRef, reconnectRef, openByFormKeyRef,
  });

  const search = useShellSearch({ loadOrderSummary: env.loadOrderSummary, setErrorStr: s.setErrorStr, copyMany: conflict.copyMany });
  const actions = useShellActions({
    setStatus: s.setStatus, setErrorStr: s.setErrorStr, setProgress: s.setProgress, setPlugins: env.setPlugins,
    refreshNavigator: env.refreshNavigator, refreshPlugins: env.refreshPlugins,
    hasOpenRecord: Boolean(rec.openRecord), reloadMatrix: rec.reloadMatrix, handleSelectMenu: s.handleSelectMenu,
    session: env.envLoads,
  });
  const tour = useShellTour({
    setActiveView: s.setActiveView, setOpenTabs: s.setOpenTabs, ensureTabActive: s.ensureTabActive,
    setShowLoadGame: s.setShowLoadGame, setShowSettings: s.setShowSettings,
    setSettingsSection: s.setSettingsSection, handleSelectMenu: s.handleSelectMenu,
  });
  const [clipRequest, clearClipRequest] = useHkxClipRequests(useCallback(() => s.handleSelectMenu('hkx'), [s]));

  const handledRailJump = useRef<typeof s.railJump>(null);
  useEffect(() => {
    if (s.activeView === 'records' && s.railJump && s.railJump !== handledRailJump.current && !rec.recordLoading) {
      handledRailJump.current = s.railJump;
      if (rec.openRecord?.matrix.FormKey === s.railJump.formKey) jumpToRecordTarget(s.railJump.target);
    }
  }, [s.activeView, s.railJump, rec.recordLoading, rec.openRecord]);

  const openRecordKey = rec.openRecord?.matrix.FormKey;
  const openRecordTitle = rec.openRecord?.title;
  useEffect(() => {
    setOpenRecordContext(openRecordKey ? { title: openRecordTitle ?? openRecordKey, formKey: openRecordKey } : null);
  }, [openRecordKey, openRecordTitle]);

  useLayoutEffect(() => {
    reconnectRef.current = () => {
      emitPluginChanged({ Type: 'PluginChanged', Target: '', Method: 'Reconnect', Plugin: '' });
      void actions.handleRefresh();
    };
    reloadMatrixRef.current = rec.reloadMatrix;
    openByFormKeyRef.current = openByFormKey;
  });

  const [prevOpenKey, setPrevOpenKey] = useState(rec.activeKey);
  if (prevOpenKey !== rec.activeKey) {
    setPrevOpenKey(rec.activeKey);
    // A tab closing (by the user or a game load) must not move the user to another view.
    const closed = prevOpenKey !== '' && !rec.openRecords.some(r => recordTabId(r) === prevOpenKey);
    if (rec.openRecord && !closed) { s.ensureTabActive('records'); s.setRecordTab('grid'); }
  }

  return { s, startup, layout, rec, env, recordNav, conflict, bridge, search, actions, tour, openRecordInView, openHit, openByFormKey, clipRequest, clearClipRequest };
}

export function buildRecordsProps(c: ReturnType<typeof useMainShellController>): RecordsWorkspaceProps {
  const { s, rec, env, conflict, bridge, search, actions } = c;
  return {
    treeMode: s.treeMode, onChangeTreeMode: s.setTreeMode, startupFilter: s.startupFilter,
    plugins: env.plugins, backend: env.backend,
    onOpenLoadGame: () => s.setShowLoadGame(true),
    onScanConflicts: () => { void actions.handleScanConflicts(); },
    onScanBrokenRefs: () => { void actions.handleScanBrokenRefs(); },
    brokenRefsScanning: actions.brokenRefsScanning,
    onRefresh: () => { void actions.handleRefresh(); },
    search: search.search, onChangeSearch: search.changeSearch,
    searchRegex: search.searchRegex, onToggleSearchRegex: () => search.setSearchRegex(on => !on),
    searchResults: search.searchResults,
    errorStr: s.errorStr, onClearError: () => s.setErrorStr(''), onSetError: s.setErrorStr,
    favourites: actions.favourites, favouritesOpen: actions.favouritesOpen,
    onToggleFavourites: () => actions.setFavouritesOpen(o => !o),
    onRemoveFavourite: actions.handleRemoveFavourite,
    recSel: search.recSel, recPicked: search.recPicked, recHidden: search.recHidden,
    recDupes: search.recDupes, recComparing: search.recComparing, conflictBusy: conflict.conflictBusy,
    onSelectHit: search.selectHit, onClearRecSel: search.clearRecSel,
    onCopyRecs: () => { void search.copyRecs(); }, onCompareRecs: search.compareRecords,
    onOpenRecordInView: c.openRecordInView, onOpenHit: c.openHit,
    onOpenByFormKey: async (formKey, plugin) => { await c.openByFormKey(formKey, plugin); },
    conflicts: conflict.conflicts, conflictSel: conflict.conflictSel,
    onRescanConflicts: () => conflict.setConflicts(null),
    onBatchCopyConflicts: () => { void conflict.batchCopyAsOverride(); },
    onBuildConflictPatch: kind => { void conflict.buildPatch(kind); },
    onSelectConflict: conflict.selectConflict, onClearConflictSel: conflict.clearConflictSelection,
    openRecords: rec.openRecords, activeKey: rec.activeKey, openRecord: rec.openRecord,
    recordLoading: rec.recordLoading, recordTab: s.recordTab,
    onSelectRecordTab: rec.selectRecordTab, onCloseRecordTab: rec.closeRecordTab,
    onRecordTabChange: s.setRecordTab, onReloadMatrix: rec.reloadMatrix, onRefreshMatrices: rec.refreshMatrices,
    aiHighlightField: bridge.aiHighlightField, aiHighlightSeq: bridge.aiHighlightSeq,
    onPluginsChanged: () => { env.refreshPlugins().catch(err => s.setErrorStr(`Plugin list refresh failed: ${err}`)); },
    compareView: search.compareView, onCloseCompareView: search.closeCompareView,
    mcpFeed: bridge.mcpFeed, mcpActive: bridge.mcpActive, onClearMcpFeed: () => bridge.setMcpFeed([]),
    undoSession: String(env.envLoads), onSetStatus: s.setStatus,
  };
}

export function computeShellViewMeta(c: ReturnType<typeof useMainShellController>) {
  const { s, startup, layout, rec, env, actions, tour } = c;
  const showRail = layout.railVisible && (s.activeView === 'records' || (s.activeView === 'home' && rec.openRecord !== null));
  const tourSuspended = s.showLoadGame || s.showSettings || s.showHelp || s.showFindText
    || actions.brokenRefsReport !== null || env.envLoading || tour.showMe !== null;
  const updateAvailableVersion = startup.updateInfo?.updateAvailable && !startup.updateDismissed
    ? startup.updateInfo.latestVersion
    : undefined;
  const shellClass = `shell-container animate-fade-in ${showRail ? 'rail-on' : 'rail-off'} ${layout.chatVisible ? 'chat-on' : 'chat-off'}`;
  const chatStyle = layout.chatVisible ? { width: layout.chatWidth } : { display: 'none' as const };
  const pluginCount = env.loadOrderSummary?.PluginCount ?? env.plugins.length;
  const totalRecords = env.loadOrderSummary?.TotalRecords ?? 0;
  const loadOrder = env.loadOrderSummary?.Plugins ?? env.plugins.map(p => p.Key);
  const mo2Loaded = Boolean(env.mo2Status?.loaded);
  const mo2Stale = Boolean(env.mo2Status?.loaded && env.mo2Status.stale);
  return { showRail, tourSuspended, updateAvailableVersion, shellClass, chatStyle, pluginCount, totalRecords, loadOrder, mo2Loaded, mo2Stale };
}
