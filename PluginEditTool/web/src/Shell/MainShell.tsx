import { useState, useEffect, useLayoutEffect, useRef, useCallback, type ReactNode } from 'react';
import PapyrusPanel from '../panels/papyrus/PapyrusPanel';
import SwfPanel from '../panels/swf/SwfPanel';
import NifPanel, { type NifOpenRequest } from '../panels/nif/NifPanel';
import SliderStudioPanel from '../panels/nif/SliderStudioPanel';
import AssetPipelinePanel from '../panels/assetpipeline/AssetPipelinePanel';
import ArchivePanel, { type ArchiveOpenRequest } from '../panels/archive/ArchivePanel';
import TextureScanPanel from '../panels/texturescan/TextureScanPanel';
import ModExportPanel from '../panels/export/ModExportPanel';
import LocalizationPanel from '../panels/record/LocalizationPanel';
import InnrPanel from '../panels/innr/InnrPanel';
import ItemSorterPanel from '../panels/itemsorter/ItemSorterPanel';
import AudioPanel from '../panels/audio/AudioPanel';
import FomodPanel from '../panels/fomod/FomodPanel';
import MaterialPanel from '../panels/material/MaterialPanel';
import CellPanel from '../panels/cell/CellPanel';
import CrashLogPanel from '../panels/diagnostics/CrashLogPanel';
import PrevisPanel from '../panels/previs/PrevisPanel';
import LoadOrderHealthPanel from '../panels/loadorder/LoadOrderHealthPanel';
import NavmeshPanel from '../panels/navmesh/NavmeshPanel';
import PapyrusLogPanel from '../panels/diagnostics/PapyrusLogPanel';
import ApplyScriptPanel from '../panels/applyscript/ApplyScriptPanel';
import LoadOrderReportPanel from '../panels/loadorder/LoadOrderReportPanel';
import PatchRulesPanel from '../panels/patchrules/PatchRulesPanel';
import ModGroupsPanel from '../panels/plugin/ModGroupsPanel';
import PatchToolsPanel from '../panels/plugin/PatchToolsPanel';
import BlueprintPanel from '../Blueprint/BlueprintPanel';
import HkxPanel from '../panels/hkx/HkxPanel';
import LodPanel from '../panels/lod/LodPanel';
import PatcherIniPanel from '../panels/patcherini/PatcherIniPanel';
import SaveCleanerPanel from '../panels/save/SaveCleanerPanel';
import DebugChecksPanel from '../panels/debug/DebugChecksPanel';
import DebugToolsPanel from '../panels/debug/DebugToolsPanel';
import { debugChecksEnabled } from '../panels/debug/debugChecksClient';
import { readFavourites, removeFavourite, FAVOURITES_CHANGED } from './favourites';
import { emitPluginChanged } from '../panels/plugin/pluginChangedBus';
import { jumpToRecordTarget } from '../panels/record/inspectorBus';
import { emitPopoutWindow, parsePopoutWindowEvent } from '../popout/cellPopoutProtocol';
import SettingsModal from './SettingsModal';
import ChatPanel from './ChatPanel';
import TopBar, { type ShellTab } from './TopBar';
import ToolHub from './ToolHub';
import DetailRail from './DetailRail';
import StatusBar from './StatusBar';
import HelpModal from './HelpModal';
import { setOpenRecordContext } from '../assistant/openRecordContext';
import FindTextModal from '../panels/search/FindTextModal';
import { useFindTextShortcut } from '../panels/search/useFindTextShortcut';
import LoadGameModal from './LoadGameModal';
import OnboardingTour from './OnboardingTour';
import TutorialPanel from '../tutorial/TutorialPanel';
import { showMeStep } from '../tutorial/showMe';
import { OPEN_LESSON_EVENT } from '../tutorial/openLesson';
import { useHkxClipRequests } from '../Editors/animation/idlePreview';
import { ONBOARDING_STORAGE_KEY, TOUR_STEPS, type TourStep } from './tourSteps';
import { openNewWorkspaceWindow } from '../popout/hkxPopoutProtocol';
import BrokenRefsModal from './BrokenRefsModal';
import EnvLoadingOverlay from './EnvLoadingOverlay';
import RecordsWorkspace, { type McpLiveMsg } from './RecordsWorkspace';
import { type TopMenuItemId, type WorkbenchTabId } from './shellNav';
import { WorkbenchActiveContext } from './workbenchContext';
import { useRecordOpening } from './useRecordOpening';
import { useRecordNav } from './useRecordNav';
import { useEnvironment } from './useEnvironment';
import { useCompareSelected, useConflictBatch } from './useConflictBatch';
import { selectRow, type ConflictSelection, type SelectMode } from './conflictSelection';
import type { SearchHit, UpdateCheckResult } from '../core/backend';
import type { RecordTab } from '../panels/record/RecordView';
import { errorMessage } from '../core/errors';
import { takeStartupFilter, takeStartupView } from '../core/startupOptions';
import { parseFilterSpec, type RecordFilter } from './recordFilter';
import { rejectionMessage } from './rejectionMessage';
import EditorsHome from '../Editors/EditorsHome';
import './MainShell.css';

interface HostMessage {
  Type?: string;
  Text?: string;
  Value?: number;
  Target?: string;
  Method?: string;
  Plugin?: string;
}

const hitKey = (h: SearchHit) => `${h.FormKey}|${h.Plugin}`;
const SEARCH_ERROR_PREFIX = 'Search failed: ';
const clearSearchError = (shown: string) => (shown.startsWith(SEARCH_ERROR_PREFIX) ? '' : shown);
const isFirstLaunch = (): boolean => {
  try {
    if (window.location.hash.startsWith('#/popout/')) return false;
    return localStorage.getItem(ONBOARDING_STORAGE_KEY) !== '1';
  } catch {
    return false;
  }
};

export default function MainShell() {
  const [openTabs, setOpenTabs] = useState<WorkbenchTabId[]>(['records']);
  const [archiveRequest, setArchiveRequest] = useState<ArchiveOpenRequest | null>(null);
  const clearArchiveRequest = useCallback(() => setArchiveRequest(null), []);
  const [nifRequest, setNifRequest] = useState<NifOpenRequest | null>(null);
  const clearNifRequest = useCallback(() => setNifRequest(null), []);
  const [startupFilter] = useState<RecordFilter | null>(() => {
    const spec = takeStartupFilter();
    return spec === null ? null : parseFilterSpec(spec).filter ?? null;
  });
  const [activeView, setActiveView] = useState<ShellTab>(
    () => (isFirstLaunch() && takeStartupView() === null && startupFilter === null ? 'home' : 'records'));
  const [treeMode, setTreeMode] = useState<'files' | 'conflicts'>(
    () => startupFilter ? 'files' : (takeStartupView() ?? ((localStorage.getItem('treeMode') as 'files' | 'conflicts') || 'files')));
  useEffect(() => { localStorage.setItem('treeMode', treeMode); }, [treeMode]);

  const [showSettings, setShowSettings] = useState(false);
  const [settingsSection, setSettingsSection] = useState<string | undefined>(undefined);
  const [updateInfo, setUpdateInfo] = useState<UpdateCheckResult | null>(null);
  const [updateDismissed, setUpdateDismissed] = useState(false);
  const [debugChecksOn, setDebugChecksOn] = useState(false);
  const [showHelp, setShowHelp] = useState(false);
  const [showFindText, setShowFindText] = useState(false);
  useFindTextShortcut(useCallback(() => setShowFindText(true), []));
  const [showLoadGame, setShowLoadGame] = useState(false);
  const [tourStepIndex, setTourStepIndex] = useState<number | null>(() => (isFirstLaunch() ? 0 : null));
  const [showMe, setShowMe] = useState<TourStep | null>(null);
  const tourActiveRef = useRef(tourStepIndex !== null);
  useLayoutEffect(() => { tourActiveRef.current = tourStepIndex !== null; });

  useEffect(() => { void debugChecksEnabled().then(setDebugChecksOn); }, []);
  useEffect(() => {
    let cancelled = false;
    (async () => {
      const updater = window.chrome?.webview?.hostObjects?.updater;
      if (!updater?.CheckForUpdates) return;
      try {
        const settingsHost = window.chrome?.webview?.hostObjects?.settings;
        if (settingsHost?.GetSettings) {
          const parsedSettings = JSON.parse(await settingsHost.GetSettings()) as { AutoCheckUpdates?: boolean };
          if (parsedSettings.AutoCheckUpdates === false) return;
        }
        const raw = await updater.CheckForUpdates();
        const checked = JSON.parse(raw) as UpdateCheckResult;
        if (!cancelled && checked.updateAvailable) setUpdateInfo(checked);
      } catch {
        if (!cancelled) setUpdateInfo(null);
      }
    })();
    return () => { cancelled = true; };
  }, []);

  const [railJump, setRailJump] = useState<{ target: string; formKey: string } | null>(null);
  const handledRailJump = useRef<typeof railJump>(null);
  const [railVisible, setRailVisible] = useState(true);
  const [chatVisible, setChatVisible] = useState(() => localStorage.getItem('chatVisible') === '1');
  const toggleChat = () => {
    setChatVisible(v => {
      const next = !v;
      localStorage.setItem('chatVisible', next ? '1' : '0');
      return next;
    });
  };
  const [chatWidth, setChatWidth] = useState(() => Number(localStorage.getItem('chatWidth') || 320));

  const onChatResizeStart = useCallback((e: React.MouseEvent) => {
    e.preventDefault();
    const startX = e.clientX;
    const startW = chatWidth;
    const onMove = (mv: MouseEvent) => {
      const w = Math.max(240, Math.min(800, startW + (startX - mv.clientX)));
      setChatWidth(w);
      localStorage.setItem('chatWidth', String(w));
    };
    const onUp = () => {
      document.removeEventListener('mousemove', onMove);
      document.removeEventListener('mouseup', onUp);
      document.body.style.cursor = '';
      document.body.style.userSelect = '';
    };
    document.addEventListener('mousemove', onMove);
    document.addEventListener('mouseup', onUp);
    document.body.style.cursor = 'col-resize';
    document.body.style.userSelect = 'none';
  }, [chatWidth]);

  const [isDark, setIsDark] = useState(() => localStorage.getItem('theme') !== 'light');
  useEffect(() => {
    document.documentElement.setAttribute('data-theme', isDark ? 'dark' : 'light');
    localStorage.setItem('theme', isDark ? 'dark' : 'light');
  }, [isDark]);

  const [recordTab, setRecordTab] = useState<RecordTab>('grid');
  const [errorStr, setErrorStr] = useState<string>('');
  const [status, setStatus] = useState<string>('');
  const [progress, setProgress] = useState<number | null>(null);

  const {
    openRecords, activeKey, selectRecordTab, recordLoading, openRecord, closeRecordTab,
    openRecordInView: openRecordInViewRaw, openHit: openHitRaw, openByFormKey: openByFormKeyRaw, reloadMatrix,
  } = useRecordOpening(setErrorStr);

  useEffect(() => {
    if (activeView === 'records' && railJump && railJump !== handledRailJump.current && !recordLoading) {
      handledRailJump.current = railJump;
      if (openRecord?.matrix.FormKey === railJump.formKey) jumpToRecordTarget(railJump.target);
    }
  }, [activeView, railJump, recordLoading, openRecord]);

  const ensureTabActive = (id: WorkbenchTabId) => {
    setOpenTabs(prev => (prev.includes(id) ? prev : [...prev, id]));
    setActiveView(id);
  };

  const openInRecords = <A extends unknown[], R>(fn: (...args: A) => R) => (...args: A): R => {
    ensureTabActive('records');
    return fn(...args);
  };
  const openRecordInView = openInRecords(openRecordInViewRaw);
  const openHit = openInRecords(openHitRaw);
  const openByFormKey = openInRecords(openByFormKeyRaw);

  const {
    plugins, setPlugins, backend, envLoading, envLoads, envCancelling, cancelEnvLoad, mo2Status, recordTypes, loadOrderSummary,
    refreshNavigator, refreshPlugins, handleLoadEnv, handleLoadMo2, handleOpenMo2Path, handleLoadVanillaFolder,
  } = useEnvironment({ setErrorStr, setProgress, setStatus });

  const recordNav = useRecordNav({
    current: openRecord ? { formKey: openRecord.matrix.FormKey, title: openRecord.title, plugin: openRecord.plugin } : null,
    hasTab: formKey => openRecords.some(r => r.matrix?.FormKey === formKey),
    selectTab: formKey => { ensureTabActive('records'); selectRecordTab(formKey); },
    openByFormKey,
    session: envLoads,
    loadedPlugins: loadOrderSummary?.Plugins ?? null,
    profile: mo2Status?.profile,
    notify: setStatus,
    fail: setErrorStr,
  });

  const {
    conflicts, setConflicts, conflictSel, conflictBusy, batchCopyAsOverride, buildPatch,
    selectConflict, clearConflictSelection, copyMany,
  } = useConflictBatch({
    activeTab: activeView === 'records' ? 'explorer' : activeView,
    treeMode,
    setStatus,
    setErrorStr,
  });

  const loadOrderKey = loadOrderSummary ? JSON.stringify(loadOrderSummary) : '';
  const [prevLoadOrderKey, setPrevLoadOrderKey] = useState(loadOrderKey);
  if (prevLoadOrderKey !== loadOrderKey) {
    setPrevLoadOrderKey(loadOrderKey);
    if (prevLoadOrderKey) {
      setConflicts(null);
      clearConflictSelection();
    }
  }

  const [favourites, setFavourites] = useState(readFavourites);
  const [favouritesOpen, setFavouritesOpen] = useState(
    () => localStorage.getItem('favouritesOpen') !== 'false');
  useEffect(() => { localStorage.setItem('favouritesOpen', String(favouritesOpen)); }, [favouritesOpen]);
  useEffect(() => {
    const sync = () => setFavourites(readFavourites());
    window.addEventListener(FAVOURITES_CHANGED, sync);
    return () => window.removeEventListener(FAVOURITES_CHANGED, sync);
  }, []);

  const [mcpFeed, setMcpFeed] = useState<McpLiveMsg[]>([]);
  const [mcpActive, setMcpActive] = useState(false);
  const mcpActiveTimerRef = useRef<ReturnType<typeof setTimeout> | null>(null);

  const [aiHighlightField, setAiHighlightField] = useState('');
  const highlightTimerRef = useRef<ReturnType<typeof setTimeout> | null>(null);
  const [aiHighlightSeq, setAiHighlightSeq] = useState(0);

  const openRecordRef = useRef(openRecord);
  const reloadMatrixRef = useRef<() => Promise<void>>(async () => {});
  const reconnectRef = useRef<() => void>(() => {});
  const openByFormKeyRef = useRef<(formKey: string, pluginName: string) => Promise<unknown>>(async () => {});
  useLayoutEffect(() => { openRecordRef.current = openRecord; });
  const openRecordKey = openRecord?.matrix.FormKey;
  const openRecordTitle = openRecord?.title;
  useEffect(() => {
    setOpenRecordContext(openRecordKey ? { title: openRecordTitle ?? openRecordKey, formKey: openRecordKey } : null);
  }, [openRecordKey, openRecordTitle]);

  const [search, setSearch] = useState('');
  const [searchResults, setSearchResults] = useState<SearchHit[] | null>(null);
  const [searchRegex, setSearchRegex] = useState(false);

  useEffect(() => {
    const handleRejection = (event: PromiseRejectionEvent) => {
      console.error('Unhandled promise rejection', event.reason);
      setErrorStr(rejectionMessage(event.reason));
    };
    window.addEventListener('unhandledrejection', handleRejection);

    const onMessage = (e: MessageEvent) => {
      const data = (typeof e.data === 'string' ? JSON.parse(e.data) : e.data) as HostMessage | null;
      if (!data || !data.Type) return;
      if (data.Type === 'SetStatus') setStatus(data.Text || '');
      if (data.Type === 'SetProgress') setProgress((data.Value ?? 0) < 0 ? null : data.Value ?? null);
      if (data.Type === 'PluginChanged') {
        emitPluginChanged({ Type: 'PluginChanged', Target: data.Target ?? '', Method: data.Method ?? '', Plugin: data.Plugin ?? '' });
      }
      if (data.Type === 'EventStreamReconnected') reconnectRef.current();
      if (data.Type === 'PopoutWindow') {
        const popout = parsePopoutWindowEvent(data);
        if (popout) emitPopoutWindow(popout);
      }
      if (data.Type === 'McpLive') {
        const ev: McpLiveMsg = { ...(data as Omit<McpLiveMsg, 'ts' | 'isNew'>), ts: Date.now(), isNew: true };
        setMcpFeed(prev => [ev, ...prev].slice(0, 12));
        setMcpActive(true);
        if (mcpActiveTimerRef.current) clearTimeout(mcpActiveTimerRef.current);
        mcpActiveTimerRef.current = setTimeout(() => setMcpActive(false), 2000);
        if (ev.IsWrite && ev.Record) {
          const cur = openRecordRef.current;
          if (cur && cur.matrix.FormKey === ev.Record) {
            reloadMatrixRef.current();
          } else {
            openByFormKeyRef.current(ev.Record, ev.Plugin);
          }

          if (ev.Field) {
            if (highlightTimerRef.current) clearTimeout(highlightTimerRef.current);
            setAiHighlightField(ev.Field);
            setAiHighlightSeq(s => s + 1);
            setRecordTab('grid');
            highlightTimerRef.current = setTimeout(() => setAiHighlightField(''), 3000);
          }
        } else if (ev.IsWrite && openRecordRef.current) {
          reloadMatrixRef.current();
        }
      }
    };

    window.chrome?.webview?.addEventListener('message', onMessage);

    return () => {
      window.removeEventListener('unhandledrejection', handleRejection);
      window.chrome?.webview?.removeEventListener('message', onMessage);
    };
  }, []);

  const [brokenRefsReport, setBrokenRefsReport] = useState<string | null>(null);
  const [brokenRefsScanning, setBrokenRefsScanning] = useState(false);

  const handleScanConflicts = async () => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b) return;
    try {
      const summary = await b.ScanConflicts();
      setStatus(summary);
      await refreshPlugins();
    } catch (err) {
      setErrorStr(errorMessage(err) ?? JSON.stringify(err));
    } finally {
      setProgress(null);
    }
  };

  const handleScanBrokenRefs = async () => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b) return;
    setBrokenRefsScanning(true);
    setStatus('Scanning for broken references...');
    try {
      const report = await b.ScanBrokenRefs();
      setBrokenRefsReport(report);
      setStatus('Broken-ref scan complete.');
    } catch (err) {
      setErrorStr(errorMessage(err) ?? JSON.stringify(err));
    } finally {
      setBrokenRefsScanning(false);
      setProgress(null);
    }
  };

  const searchRequest = useRef(0);
  useEffect(() => {
    const q = search.trim();
    const request = ++searchRequest.current;
    if (q.length < 2) return;
    const t = setTimeout(async () => {
      const back = window.chrome?.webview?.hostObjects?.backend;
      if (!back) return;
      try {
        const hits = JSON.parse(await back.SearchRecords(q, '', searchRegex));
        if (request !== searchRequest.current) return;
        setSearchResults(hits);
        setErrorStr(clearSearchError);
      } catch (err) {
        if (request !== searchRequest.current) return;
        if (!searchRegex) setSearchResults([]);
        setErrorStr(SEARCH_ERROR_PREFIX + (errorMessage(err) ?? JSON.stringify(err)));
      }
    }, 300);
    return () => clearTimeout(t);
  }, [search, searchRegex]);

  const changeSearch = (v: string) => {
    setSearch(v);
    if (v.trim().length < 2) { setSearchResults(null); setErrorStr(clearSearchError); }
  };

  const [recSel, setRecSel] = useState<ConflictSelection>({});
  const [recAnchor, setRecAnchor] = useState<string | null>(null);
  const [recHits, setRecHits] = useState<Record<string, SearchHit>>({});
  const { comparing: recComparing, view: compareView, compare: compareRecords, closeView: closeCompareView } = useCompareSelected();
  const visibleHits = searchResults ?? [];
  const visibleKeys = new Set(visibleHits.map(hitKey));
  const loadedSet = loadOrderSummary?.Plugins ? new Set(loadOrderSummary.Plugins) : null;
  const recPicked = Object.keys(recSel).filter(k => recSel[k]).map(k => recHits[k])
    .filter(h => !loadedSet || loadedSet.has(h.Plugin));
  const recHidden = recPicked.filter(h => !visibleKeys.has(hitKey(h))).length;
  const recDupes = new Set(recPicked.map(h => h.FormKey)).size !== recPicked.length;

  const selectHit = (h: SearchHit, mode: SelectMode) => {
    const next = selectRow(visibleHits.map(hitKey), recSel, recAnchor, hitKey(h), mode);
    setRecSel(next.sel);
    setRecAnchor(next.anchor);
    setRecHits(prev => ({
      ...Object.fromEntries(visibleHits.filter(v => next.sel[hitKey(v)] && !(hitKey(v) in prev)).map(v => [hitKey(v), v])),
      ...prev,
      [hitKey(h)]: h,
    }));
  };
  const clearRecSel = () => { setRecSel({}); setRecAnchor(null); setRecHits({}); };
  const copyRecs = async () => {
    if (await copyMany(recPicked.map(h => ({ formKey: h.FormKey, source: h.Plugin, editorId: h.EditorID })))) clearRecSel();
  };

  const handleRefresh = async () => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b) return;
    try {
      const json = await b.RefreshTree();
      setPlugins(JSON.parse(json));
      await refreshNavigator();
      if (openRecord) await reloadMatrix();
      setStatus('Refreshed.');
    } catch (err) {
      setErrorStr(errorMessage(err) ?? JSON.stringify(err));
    }
  };
  useLayoutEffect(() => {
    reconnectRef.current = () => {
      emitPluginChanged({ Type: 'PluginChanged', Target: '', Method: 'Reconnect', Plugin: '' });
      void handleRefresh();
    };
    reloadMatrixRef.current = reloadMatrix;
    openByFormKeyRef.current = openByFormKey;
  });

  const [prevOpenKey, setPrevOpenKey] = useState(activeKey);
  if (prevOpenKey !== activeKey) {
    setPrevOpenKey(activeKey);
    if (openRecord) {
      setOpenTabs(prev => (prev.includes('records') ? prev : [...prev, 'records']));
      setActiveView('records');
      setRecordTab('grid');
    }
  }

  const commandSearch = useCallback(async (q: string): Promise<SearchHit[]> => {
    const back = window.chrome?.webview?.hostObjects?.backend;
    if (!back) return [];
    try { return JSON.parse(await back.SearchRecords(q, '')); }
    catch (err) { setErrorStr(SEARCH_ERROR_PREFIX + (errorMessage(err) ?? JSON.stringify(err))); return []; }
  }, []);

  const closeRecord = () => {
    if (!openRecord) return;
    closeRecordTab(openRecord.matrix.FormKey);
  };

  const handleSelectMenu = useCallback((id: TopMenuItemId) => {
    if (id === 'settings') {
      setSettingsSection(undefined);
      setShowSettings(true);
      return;
    }
    if (id === 'home') {
      setActiveView('home');
      return;
    }
    setOpenTabs(prev => (prev.includes(id) ? prev : [...prev, id]));
    setActiveView(id);
  }, []);

  const startShowMe = useCallback((targetId: string) => {
    const step = showMeStep(targetId);
    if (!step) return;
    handleSelectMenu(step.targetView);
    setShowMe(step);
  }, [handleSelectMenu]);

  const [lessonRequest, setLessonRequest] = useState<{ id: string; n: number } | null>(null);
  useEffect(() => {
    const open = (event: Event) => {
      const id = (event as CustomEvent<{ id?: string }>).detail?.id;
      if (!id) return;
      setLessonRequest(prev => ({ id, n: (prev?.n ?? 0) + 1 }));
      handleSelectMenu('tutorial');
    };
    window.addEventListener(OPEN_LESSON_EVENT, open);
    return () => window.removeEventListener(OPEN_LESSON_EVENT, open);
  }, [handleSelectMenu]);

  const [clipRequest, clearClipRequest] = useHkxClipRequests(useCallback(() => handleSelectMenu('hkx'), [handleSelectMenu]));

  const endShowMe = useCallback(() => {
    setShowMe(null);
    handleSelectMenu('tutorial');
  }, [handleSelectMenu]);

  const navigateToTourStep = useCallback((idx: number) => {
    const target = TOUR_STEPS[idx]?.targetView;
    if (!target) return;
    if (target === 'home') {
      setActiveView('home');
    } else {
      setOpenTabs(prev => (prev.includes(target) ? prev : [...prev, target]));
      setActiveView(target);
    }
  }, []);

  const startTour = useCallback(() => {
    setTourStepIndex(0);
    navigateToTourStep(0);
  }, [navigateToTourStep]);

  const finishTour = useCallback(() => {
    setTourStepIndex(null);
    try {
      localStorage.setItem(ONBOARDING_STORAGE_KEY, '1');
    } catch {
      return;
    }
  }, []);

  const handleTourNext = useCallback(() => {
    if (tourStepIndex === null) return;
    if (tourStepIndex >= TOUR_STEPS.length - 1) {
      finishTour();
      return;
    }
    const nextIdx = tourStepIndex + 1;
    setTourStepIndex(nextIdx);
    navigateToTourStep(nextIdx);
  }, [tourStepIndex, finishTour, navigateToTourStep]);

  const handleTourBack = useCallback(() => {
    if (tourStepIndex === null) return;
    const prevIdx = Math.max(0, tourStepIndex - 1);
    setTourStepIndex(prevIdx);
    navigateToTourStep(prevIdx);
  }, [tourStepIndex, navigateToTourStep]);

  const runGameLoad = async (loader: () => Promise<boolean>) => {
    const loaded = await loader();
    if (loaded && !tourActiveRef.current) {
      ensureTabActive('records');
    }
  };

  const handleTourAction = useCallback((kind: NonNullable<TourStep['actionKind']>) => {
    if (kind === 'open-load-game') {
      setShowLoadGame(true);
    } else if (kind === 'open-settings') {
      setSettingsSection(undefined);
      setShowSettings(true);
    }
  }, []);

  const handleCloseTab = (id: WorkbenchTabId) => {
    const idx = openTabs.indexOf(id);
    if (idx === -1) return;
    const remaining = openTabs.filter(tab => tab !== id);
    setOpenTabs(remaining);
    if (activeView === id) {
      if (remaining.length === 0) {
        setActiveView('home');
      } else {
        setActiveView(remaining[Math.max(0, idx - 1)]);
      }
    }
  };

  const renderWorkbenchPane = (id: WorkbenchTabId): ReactNode => {
    switch (id) {
      case 'records':
        return (
          <RecordsWorkspace
            treeMode={treeMode}
            onChangeTreeMode={setTreeMode}
            startupFilter={startupFilter}
            plugins={plugins}
            backend={backend}
            onOpenLoadGame={() => setShowLoadGame(true)}
            onScanConflicts={() => { void handleScanConflicts(); }}
            onScanBrokenRefs={() => { void handleScanBrokenRefs(); }}
            brokenRefsScanning={brokenRefsScanning}
            onRefresh={() => { void handleRefresh(); }}
            search={search}
            onChangeSearch={changeSearch}
            searchRegex={searchRegex}
            onToggleSearchRegex={() => setSearchRegex(on => !on)}
            searchResults={searchResults}
            errorStr={errorStr}
            onClearError={() => setErrorStr('')}
            onSetError={setErrorStr}
            favourites={favourites}
            favouritesOpen={favouritesOpen}
            onToggleFavourites={() => setFavouritesOpen(o => !o)}
            onRemoveFavourite={key => { removeFavourite(key); setFavourites(readFavourites()); }}
            recSel={recSel}
            recPicked={recPicked}
            recHidden={recHidden}
            recDupes={recDupes}
            recComparing={recComparing}
            conflictBusy={conflictBusy}
            onSelectHit={selectHit}
            onClearRecSel={clearRecSel}
            onCopyRecs={() => { void copyRecs(); }}
            onCompareRecs={compareRecords}
            onOpenRecordInView={openRecordInView}
            onOpenHit={openHit}
            onOpenByFormKey={async (formKey, plugin) => { await openByFormKey(formKey, plugin); }}
            conflicts={conflicts}
            conflictSel={conflictSel}
            onRescanConflicts={() => setConflicts(null)}
            onBatchCopyConflicts={() => { void batchCopyAsOverride(); }}
            onBuildConflictPatch={kind => { void buildPatch(kind); }}
            onSelectConflict={selectConflict}
            onClearConflictSel={clearConflictSelection}
            openRecords={openRecords}
            activeKey={activeKey}
            openRecord={openRecord}
            recordLoading={recordLoading}
            recordTab={recordTab}
            onSelectRecordTab={selectRecordTab}
            onCloseRecordTab={closeRecordTab}
            onRecordTabChange={setRecordTab}
            onReloadMatrix={reloadMatrix}
            aiHighlightField={aiHighlightField}
            aiHighlightSeq={aiHighlightSeq}
            onPluginsChanged={() => { void refreshPlugins(); }}
            compareView={compareView}
            onCloseCompareView={closeCompareView}
            mcpFeed={mcpFeed}
            mcpActive={mcpActive}
            onClearMcpFeed={() => setMcpFeed([])}
            undoSession={String(envLoads)}
            onSetStatus={setStatus}
          />
        );
      case 'save-cleaner':
        return <SaveCleanerPanel />;
      case 'debug-tools':
        return (
          <DebugToolsPanel
            onClose={() => handleCloseTab('debug-tools')}
            onOpenChecks={debugChecksOn ? () => handleSelectMenu('debug-checks') : undefined}
            openTabs={openTabs}
            mcpFeed={mcpFeed}
            mcpActive={mcpActive}
          />
        );
      case 'papyrus': return <PapyrusPanel onClose={() => handleCloseTab('papyrus')} />;
      case 'swf': return <SwfPanel onClose={() => handleCloseTab('swf')} />;
      case 'nif': return <NifPanel onClose={() => handleCloseTab('nif')} openRequest={nifRequest} onOpenRequestHandled={clearNifRequest} />;
      case 'slider-studio': return <SliderStudioPanel onClose={() => handleCloseTab('slider-studio')} />;
      case 'asset-pipeline': return <AssetPipelinePanel onClose={() => handleCloseTab('asset-pipeline')} />;
      case 'archive': return <ArchivePanel onClose={() => handleCloseTab('archive')} openRequest={archiveRequest} onOpenRequestHandled={clearArchiveRequest} />;
      case 'texture-scan':
        return (
          <TextureScanPanel
            onClose={() => handleCloseTab('texture-scan')}
            onOpenArchive={(path, filter) => {
              setArchiveRequest({ path, filter });
              handleSelectMenu('archive');
            }}
          />
        );
      case 'mod-export': return <ModExportPanel onClose={() => handleCloseTab('mod-export')} />;
      case 'localization': return <LocalizationPanel onClose={() => handleCloseTab('localization')} />;
      case 'innr': return <InnrPanel onClose={() => handleCloseTab('innr')} />;
      case 'item-sorter': return <ItemSorterPanel onClose={() => handleCloseTab('item-sorter')} />;
      case 'audio': return <AudioPanel onClose={() => handleCloseTab('audio')} />;
      case 'fomod': return <FomodPanel onClose={() => handleCloseTab('fomod')} />;
      case 'materials': return <MaterialPanel onClose={() => handleCloseTab('materials')} />;
      case 'cell': return <CellPanel onClose={() => handleCloseTab('cell')} />;
      case 'previs': return <PrevisPanel onClose={() => handleCloseTab('previs')} />;
      case 'load-order-report': return <LoadOrderReportPanel onClose={() => handleCloseTab('load-order-report')} />;
      case 'load-order-health': return <LoadOrderHealthPanel onClose={() => handleCloseTab('load-order-health')} />;
      case 'navmesh': return <NavmeshPanel onClose={() => handleCloseTab('navmesh')} />;
      case 'crash-log':
        return (
          <CrashLogPanel
            onClose={() => handleCloseTab('crash-log')}
            onOpenRecord={(formKey, plugin) => { void openByFormKey(formKey, plugin); }}
            onOpenMesh={nifPath => { localStorage.setItem('nif.nifPath', nifPath); setNifRequest({ path: nifPath }); handleSelectMenu('nif'); }}
          />
        );
      case 'mod-groups': return <ModGroupsPanel onClose={() => handleCloseTab('mod-groups')} />;
      case 'patch-tools': return <PatchToolsPanel onClose={() => handleCloseTab('patch-tools')} />;
      case 'apply-script': return <ApplyScriptPanel onClose={() => handleCloseTab('apply-script')} />;
      case 'patch-rules': return <PatchRulesPanel onClose={() => handleCloseTab('patch-rules')} />;
      case 'blueprint': return <BlueprintPanel onClose={() => handleCloseTab('blueprint')} />;
      case 'patcher-ini': return <PatcherIniPanel onClose={() => handleCloseTab('patcher-ini')} />;
      case 'lod': return <LodPanel onClose={() => handleCloseTab('lod')} />;
      case 'papyrus-log': return <PapyrusLogPanel onClose={() => handleCloseTab('papyrus-log')} />;
      case 'debug-checks': return <DebugChecksPanel onClose={() => handleCloseTab('debug-checks')} />;
      case 'editors': return <EditorsHome onClose={() => handleCloseTab('editors')} />;
      case 'hkx': return <HkxPanel clipRequest={clipRequest} onClipRequestHandled={clearClipRequest} onClose={() => handleCloseTab('hkx')} />;
      case 'tutorial': return <TutorialPanel key={lessonRequest?.n ?? 0} initialLessonId={lessonRequest?.id} onShowMe={startShowMe} />;
    }
  };

  const showRail = railVisible && (activeView === 'records' || (activeView === 'home' && openRecord !== null));

  return (
    <div
      className={`shell-container animate-fade-in ${showRail ? 'rail-on' : 'rail-off'} ${chatVisible ? 'chat-on' : 'chat-off'}`}
    >
      {envLoading && <EnvLoadingOverlay status={status} progress={progress} cancelling={envCancelling} onCancel={cancelEnvLoad} />}

      <TopBar
        activeView={activeView}
        openTabs={openTabs}
        settingsOpen={showSettings}
        debugChecksOn={debugChecksOn}
        hasRecord={!!openRecord}
        recordTitle={openRecord?.title ?? ''}
        onSelectMenu={handleSelectMenu}
        onCloseTab={handleCloseTab}
        onCloseRecord={closeRecord}
        onOpenSettings={() => { setSettingsSection(undefined); setShowSettings(true); }}
        onOpenHelp={() => setShowHelp(true)}
        onToggleRail={() => setRailVisible(v => !v)}
        railVisible={railVisible}
        onToggleChat={toggleChat}
        chatVisible={chatVisible}
        isDark={isDark}
        onToggleTheme={() => setIsDark(v => !v)}
        onSearch={commandSearch}
        onOpenHit={openHit}
        updateAvailableVersion={updateInfo?.updateAvailable && !updateDismissed ? updateInfo.latestVersion : undefined}
        onOpenUpdates={() => { setSettingsSection('updates'); setShowSettings(true); }}
        onDismissUpdate={() => setUpdateDismissed(true)}
        onNewWindow={() => { openNewWorkspaceWindow(); }}
        onNavBack={recordNav.back}
        onNavForward={recordNav.forward}
        canNavBack={recordNav.canBack}
        canNavForward={recordNav.canForward}
      />

      <main className="main-area">
        {activeView === 'home' && (
          <ToolHub
            debugChecksOn={debugChecksOn}
            openTabs={openTabs}
            pluginCount={loadOrderSummary?.PluginCount ?? plugins.length}
            totalRecords={loadOrderSummary?.TotalRecords ?? 0}
            mo2Loaded={Boolean(mo2Status?.loaded)}
            mo2Profile={mo2Status?.profile}
            onSelectMenu={handleSelectMenu}
            onOpenLoadGame={() => setShowLoadGame(true)}
            onOpenRecords={() => ensureTabActive('records')}
            onStartTour={startTour}
            errorStr={errorStr}
            onClearError={() => setErrorStr('')}
          />
        )}

        {openTabs.map(tabId => (
          <div
            key={tabId}
            className="workbench-dock-pane"
            style={{ display: activeView === tabId ? 'flex' : 'none' }}
            aria-label={tabId === 'save-cleaner' ? 'Save Cleaner workspace' : undefined}
          >
            <WorkbenchActiveContext.Provider value={activeView === tabId}>
              {renderWorkbenchPane(tabId)}
            </WorkbenchActiveContext.Provider>
          </div>
        ))}
      </main>

      {showRail && (
        <DetailRail
          matrix={openRecord?.matrix ?? null}
          onJump={target => {
            if (openRecord) {
              ensureTabActive('records');
              setRailJump({ target, formKey: openRecord.matrix.FormKey });
            }
          }}
          onOpenConflictsTab={() => { setRecordTab('conflicts'); ensureTabActive('records'); }}
          onOpenRecord={openByFormKey}
          onAddToFilter={needle => {
            changeSearch(needle);
            ensureTabActive('records');
            setTreeMode('files');
          }}
        />
      )}

      <div className="shell-chat" style={{ display: chatVisible ? undefined : 'none', width: chatVisible ? chatWidth : undefined }}>
        <div className="chat-resizer" onMouseDown={onChatResizeStart} />
        <ChatPanel />
      </div>

      <StatusBar
        status={status}
        progress={progress}
        recordCount={loadOrderSummary?.TotalRecords ?? 0}
        visibleCount={recordTypes.reduce((n, t) => n + t.Count, 0)}
        selectedCount={openRecord ? 1 : 0}
        loadOrder={loadOrderSummary?.Plugins ?? plugins.map(p => p.Key)}
        mo2Loaded={Boolean(mo2Status?.loaded)}
        mo2Stale={Boolean(mo2Status?.loaded && mo2Status.stale)}
        mo2StaleConfig={Boolean(mo2Status?.staleConfig)}
        mo2StaleLoadOrder={Boolean(mo2Status?.staleLoadOrder)}
        mo2Profile={mo2Status?.profile}
      />

      {brokenRefsReport !== null && (
        <BrokenRefsModal report={brokenRefsReport} onClose={() => setBrokenRefsReport(null)} />
      )}

      {showHelp && <HelpModal onClose={() => setShowHelp(false)} onStartTour={startTour} onOpenTutorial={() => handleSelectMenu('tutorial')} />}

      {showFindText && <FindTextModal onClose={() => setShowFindText(false)} onOpenRecord={(formKey, plugin) => { void openByFormKey(formKey, plugin); }} />}

      {showLoadGame && (
        <LoadGameModal
          onClose={() => setShowLoadGame(false)}
          onLoadVanillaCurrent={() => runGameLoad(handleLoadEnv)}
          onBrowseVanillaFolder={() => runGameLoad(handleLoadVanillaFolder)}
          onBrowseMo2Folder={() => runGameLoad(handleLoadMo2)}
          onLoadDetectedMo2={path => runGameLoad(() => handleOpenMo2Path(path))}
          mo2Loaded={Boolean(mo2Status?.loaded)}
          mo2Profile={mo2Status?.profile}
        />
      )}

      {tourStepIndex !== null && (
        <OnboardingTour
          steps={TOUR_STEPS}
          stepIndex={tourStepIndex}
          onNext={handleTourNext}
          onBack={handleTourBack}
          onSkip={finishTour}
          onAction={handleTourAction}
          suspended={showLoadGame || showSettings || showHelp || showFindText || brokenRefsReport !== null || envLoading || showMe !== null}
        />
      )}

      {showMe && (
        <OnboardingTour
          steps={[showMe]}
          stepIndex={0}
          onNext={endShowMe}
          onBack={endShowMe}
          onSkip={endShowMe}
          onAction={() => undefined}
          hideLanguage
        />
      )}

      {showSettings && (
        <SettingsModal
          onClose={() => { setShowSettings(false); setSettingsSection(undefined); }}
          initialSection={settingsSection}
          initialUpdateInfo={updateInfo}
          onUpdateChecked={info => {
            setUpdateInfo(info);
            if (info.updateAvailable) setUpdateDismissed(false);
          }}
        />
      )}
    </div>
  );
}
