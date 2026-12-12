import { useCallback, useEffect, useLayoutEffect, useMemo, useRef, useState } from 'react';
import { useDialogs } from '../../core/useDialogs';
import { AlertTriangle, Info, Layers, List, ScrollText } from 'lucide-react';
import {
  getCell, getBackend,
  type CellEditChanges, type CellHost, type CellPairedEdit, type CellKindFilter, type CellListItem, type CellPlacedReference,
  type CellPropertiesResult, type CellPropertyChanges, type CellReferencesResult,
  type CellSortBy,
} from '../../core/backend';
import { errorText } from '../../core/errors';
import type { CellPlacementApi, CellSceneHost, CellTextureStats } from './viewport/CellViewport';
import CellViewportStage from './viewport/CellViewportStage';
import useNavmeshEditor, { useSceneAttach } from './navmesh/useNavmeshEditor';
import { loadCellTexture } from './viewport/cellTextureLoad';
import { textureStatsLog } from './viewport/cellTextureHost';
import type { PlaceMode } from '../../assetBrowser/AssetBrowser';
import ContentDrawer from '../../assetBrowser/drawer/ContentDrawer';
import { useDrawerState } from '../../assetBrowser/drawer/useDrawerState';
import { makeDragPayload } from '../../assetBrowser/placement/dragPayload';
import type { BaseObjectItem } from '../../assetBrowser/placement/baseObjects';
import { usePlaceObjects } from './patch/usePlaceObjects';
import { fetchMissingGeometry, modelPartsOf, type CellGeoMap } from './viewport/cellGeometry';
import { streamCellGeometry } from './viewport/streamCellGeometry';
import { loadWorldTerrain } from './viewport/cellTerrain';
import { createNeighbourSource } from './viewport/cellNeighbours';
import { dragStartLine } from './patch/dropDiagnostics';
import CellLogPane from './status/CellLogPane';
import { logSeverity, raiseSeverity, type LogSeverity } from './status/cellLog';
import CellPropertiesPanel, { CellLayersPanel } from './edit/CellPropertiesPanel';
import CellRecordLayers from './edit/CellRecordLayers';
import CellReferenceList from './edit/CellReferenceList';
import { useCellLayers } from './edit/useCellLayers';
import CellDetailTabs from './CellDetailTabs';
import CellToolsPanel from './tools/CellToolsPanel';
import { useDetailTab } from './cellDetailTab';
import useCellLandSection from './edit/useCellLandSection';
import useLandscapeEditor from './landscape/useLandscapeEditor';
import useWorldPropertiesSection from './edit/useWorldPropertiesSection';
import CellProgressBanner from './status/CellProgressBanner';
import CellSidebarResizer from './CellSidebarResizer';
import { useViewportWidth } from './viewport/useViewportWidth';
import { useLightingSettings } from './viewport/cellLighting';
import { useCellSky } from './viewport/useCellSky';
import CellSkyPanel from './edit/CellSkyPanel';
import { clampSidebarWidth, loadSidebarWidth, saveSidebarWidth } from '../../util/cellSidebar';
import { ReferenceInspectorDock, SelectedSummary } from './references/ReferenceInspector';
import { useReferenceInspector } from './references/useReferenceInspector';
import { referenceHasScripts } from './references/useReferenceData';
import { usePrewarmBaseObjects } from '../../assetBrowser/placement/prewarmBaseObjects';
import { cellLayerOf, MARKER_LAYER } from '../../util/cellLayer';
import { parseCellGridCoordinate } from '../../util/cellGrid';
import useCellVisibility from './useCellVisibility';
import { useCellEditCounts } from './edit/useCellEditCounts';
import { preparePatchPlugin } from './patch/cellPatchTarget';
import { useCellUndoShortcuts } from './patch/useCellUndoShortcuts';
import { useReferenceClipboard } from './patch/useReferenceClipboard';
import { useCellExternalSync } from './patch/useCellExternalSync';
import useCellTransformCommit from './patch/useCellTransformCommit';
import { CELL_VIEW_HOTKEYS } from '../../util/cellViewKeys';
import type { CollisionGeo } from '../../util/collisionGeometry';
import { useCellPopoutHost, type CellPopoutActions } from '../../popout/useCellPopoutHost';
import { useCellCatalog, useWorldspaceSearch } from './useCellCatalog';
import useReferenceRelations from './relations/useReferenceRelations';
import CellBrowserPane from './CellBrowserPane';
import CellListMenu, { type CellListMenuTarget } from './CellListMenu';
import { useCellListActions } from './patch/cellListActions';
import { usePrevisWarning } from './tools/usePrevisWarning';
import CellStudioHeader from './CellStudioHeader';

import '../papyrus/PapyrusPanel.css';
import '../nif/NifPanel.css';
import './CellPanel.css';
import type { GeoProgress } from './status/geoProgress';

const LS = (k: string, d: string) => localStorage.getItem('cell.' + k) ?? d;
const setLS = (k: string, v: string) => localStorage.setItem('cell.' + k, v);
const NO_REFERENCES: CellPlacedReference[] = [];

export default function CellPanel({ onClose, standalone = false }: { onClose: () => void; standalone?: boolean }) {
  const { pickPlugin: askForTarget, prompt: askForText, confirm } = useDialogs();
  const [cellMenu, setCellMenu] = useState<CellListMenuTarget | null>(null);
  const [catalogToken, setCatalogToken] = useState(0);
  const [cellId, setCellId] = useState(() => LS('cellId', ''));
  const [kindFilter, setKindFilter] = useState<CellKindFilter>('all');
  const [worldspaceFilter, setWorldspaceFilter] = useState('');
  const [pluginFilter, setPluginFilter] = useState('');
  const [sortBy, setSortBy] = useState<CellSortBy>('relevance');
  const [browserOpen, setBrowserOpen] = useState(() => LS('browserOpen', '1') !== '0');
  const [toolsOpen, setToolsOpen] = useState(() => LS('toolsOpen', '1') !== '0');
  const [busy, setBusy] = useState(false);
  const [status, setStatus] = useState('');
  const [result, setResult] = useState<CellReferencesResult | null>(null);
  const activeResult = useRef(result);
  const activeCellKey = useRef<string | undefined>(undefined);
  useLayoutEffect(() => {
    activeResult.current = result;
    activeCellKey.current = result?.cellFormKey;
  }, [result]);
  const [cellProps, setCellProps] = useState<CellPropertiesResult | null>(null);
  const [loadedWorldspace, setLoadedWorldspace] = useState<string | null>(null);
  const [geometry, setGeometry] = useState<CellGeoMap>({});
  const geometryCacheRef = useRef<Map<string, CellGeoMap[string]>>(new Map());
  const [log, setLog] = useState<string[]>([]);

  const [sidebarTab, setSidebarTab] = useState<'info' | 'layers' | 'refs' | 'log'>('info');
  const [lightSettings, setLightSettings] = useLightingSettings();
  const drawer = useDrawerState();
  usePrewarmBaseObjects();
  const [previewItem, setPreviewItem] = useState<BaseObjectItem | null>(null);
  const [unseen, setUnseen] = useState<LogSeverity | null>(null);
  const [sidebarPref, setSidebarPref] = useState(() => loadSidebarWidth());
  const viewportWidth = useViewportWidth();
  const sidebarWidth = clampSidebarWidth(sidebarPref, viewportWidth);

  const [picked, setSelected] = useState<CellPlacedReference | null>(null);
  const [refRevision, setRefRevision] = useState(0);
  const inspector = useReferenceInspector(viewportWidth);
  const layers = useCellLayers(result?.references ?? NO_REFERENCES);
  const selected = picked && !layers.isFrozen(picked) ? picked : null;
  const [multiKeys, setMultiKeys] = useState<string[]>([]);
  const pendingCopies = useRef<string[] | null>(null);
  const pickReference = (ref: CellPlacedReference | null) => {
    if (ref && layers.isFrozen(ref)) return;
    setSelected(ref);
    setMultiKeys(ref ? [ref.formKey] : []);
    if (ref) inspector.show('reference');
  };
  const openReferenceDetails = (ref: CellPlacedReference) => {
    setSelected(ref);
    void referenceHasScripts(ref.formKey).then(has => inspector.show(has ? 'scripts' : 'reference'));
  };
  const visibility = useCellVisibility();
  const { hiddenTypes, hiddenRefs, history, toggleType, showAllTypes, unhideAll } = visibility;
  const viewHiddenRefs = useMemo(() => layers.withLayersHidden(hiddenRefs), [layers, hiddenRefs]);

  const [pluginCount, setPluginCount] = useState<number | null>(null);
  const loadSeq = useRef(0);
  const pollTimerRef = useRef<ReturnType<typeof setInterval> | null>(null);
  const [displayedVersion, setDisplayedVersion] = useState(0);

  useEffect(() => () => {
    loadSeq.current++;
    if (pollTimerRef.current !== null) {
      clearInterval(pollTimerRef.current);
      pollTimerRef.current = null;
    }
  }, []);

  const [geoProgress, setGeoProgress] = useState<GeoProgress | null>(null);

  const [texStats, setTexStats] = useState<CellTextureStats | null>(null);
  const texStatsLoggedRef = useRef('');
  const placementApiRef = useRef<CellPlacementApi | null>(null);
  const sidebarTabRef = useRef(sidebarTab);
  useLayoutEffect(() => { sidebarTabRef.current = sidebarTab; }, [sidebarTab]);

  const cell = getCell();
  const neighbourSource = useMemo(() => createNeighbourSource(getCell), []);
  const unavailable = !cell;
  const skyData = useCellSky(cell, result?.cellFormKey);

  const appendLog = useCallback((line: string) => {
    setLog(prev => [`[${new Date().toLocaleTimeString()}] ${line}`, ...prev].slice(0, 200));
    if (sidebarTabRef.current !== 'log') setUnseen(prev => raiseSeverity(prev, logSeverity(line)));
  }, []);

  const gizmoPatchRef = useRef<string | null>(null);
  const [patchPlugin, setPatchPlugin] = useState(() => LS('gizmoPatch', ''));
  const previsWarningText = usePrevisWarning(patchPlugin || undefined, result?.cellFormKey, refRevision);
  const [patchError, setPatchError] = useState<string | null>(null);
  const busyRef = useRef(false);
  const { editCounts, refreshEditCounts } = useCellEditCounts(result?.cellFormKey, gizmoPatchRef, appendLog, () => setPatchPlugin(''));

  const onTextureStats = useCallback((s: CellTextureStats) => {
    setTexStats(s);
    const log = textureStatsLog(s);
    if (!log || texStatsLoggedRef.current === log.key) return;
    texStatsLoggedRef.current = log.key;
    for (const line of log.lines) appendLog(line);
  }, [appendLog]);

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
  const noEnv = pluginCount === 0;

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
  const { matches: wsMatches, loading: wsLoading } = useWorldspaceSearch(cell, !noEnv && pickMode === 'grid', worldspace, setStatus);

  const load = async (idOverride?: string) => {
    const id = (idOverride ?? cellId).trim();
    if (!cell || !id) return;
    setLS('cellId', id);
    await runLoad(() => cell.GetPlacedReferences(id));
  };

  const resolveWorldspaceFormKey = async (ws: string): Promise<string | null> => {
    if (!cell || !ws) return null;
    try {
      const reply = JSON.parse(await cell.ResolveWorldspaceId(ws)) as { worldspaceFormKey?: string | null };
      return reply.worldspaceFormKey ?? null;
    } catch {
      return null;
    }
  };

  const loadGrid = async (wsOverride?: string, at?: { x: number; y: number }, focusKey?: string) => {
    const ws = (wsOverride ?? worldspace).trim();
    const x = at?.x ?? parseCellGridCoordinate(gridX);
    const y = at?.y ?? parseCellGridCoordinate(gridY);
    if (!cell || !ws || x === null || y === null) return;
    setLS('worldspace', ws);
    setLS('gridX', String(x));
    setLS('gridY', String(y));
    setWorldspace(ws); setGridX(String(x)); setGridY(String(y));
    await runLoad(() => cell.GetPlacedReferencesAtGrid(ws, x, y), focusKey);
  };
  const openNeighbourReference = (ref: CellPlacedReference, at: { x: number; y: number }) => void loadGrid(loadedWorldspace ?? undefined, at, ref.formKey);

  const createExteriorCell = async () => {
    const backend = getBackend();
    if (!backend || !cell) return;
    const formKey = await resolveWorldspaceFormKey(worldspace.trim());
    const x = parseCellGridCoordinate(gridX);
    const y = parseCellGridCoordinate(gridY);
    if (!formKey || x === null || y === null) {
      const msg = !formKey
        ? 'Pick a worldspace from the list (Create Record needs its FormKey).'
        : 'Grid X and Y must be integers.';
      setStatus(msg);
      appendLog('✗ ' + msg);
      return;
    }
    const picked = await askForTarget({
      title: 'Create exterior CELL into',
      description: `New exterior CELL at (${x}, ${y}) in ${formKey}.`,
      confirmLabel: 'Create',
      defaultTarget: LS('gizmoPatch', 'CellEdits.esp'),
      extraField: { label: 'EditorID (optional)', defaultValue: '', placeholder: 'MyNewCell' },
    });
    if (!picked) {
      appendLog('x create cancelled -- no target plugin chosen.');
      return;
    }
    setBusy(true);
    setStatus('Creating exterior CELL…');
    try {
      const payload: Record<string, unknown> = { worldspace: formKey, x, y };
      if (picked.extra) payload.editorId = picked.extra;
      const failure = await preparePatchPlugin(backend, picked.target);
      if (failure) throw new Error(failure);
      const raw = await backend.CreateRecord(picked.target, 'CELL', payload);
      const created = typeof raw === 'string' ? JSON.parse(raw) : raw;
      if (!created?.formKey) throw new Error(typeof raw === 'string' ? raw : JSON.stringify(raw));
      const saveMsg = await backend.SavePlugin(picked.target, '');
      if (/error|fail/i.test(saveMsg)) {
        appendLog(`• created ${created.formKey} in memory; save: ${saveMsg}`);
        setStatus(`Created ${created.formKey}, but save reported: ${saveMsg}`);
      } else {
        appendLog(`• created exterior CELL ${created.formKey} at (${x}, ${y}) -> ${picked.target}`);
        setStatus(`Created ${created.formKey} at (${x}, ${y}).`);
        setLS('gizmoPatch', picked.target);
        setPatchPlugin(picked.target);
        gizmoPatchRef.current = picked.target;
        await loadGrid(formKey);
      }
    } catch (e) {
      const msg = e instanceof Error ? e.message : String(e);
      setStatus('Create failed: ' + msg);
      appendLog('✗ create exterior CELL: ' + msg);
    } finally {
      setBusy(false);
    }
  };

  const loadCellProperties = async (cellFormKey: string, live: () => boolean) => {
    if (!cell) return;
    try {
      const parsed = JSON.parse(await cell.GetCellProperties(cellFormKey)) as CellPropertiesResult;
      if (live()) setCellProps(parsed);
    } catch (e) {
      if (live()) {
        setCellProps(null);
        appendLog('✗ cell properties: ' + errorText(e));
      }
    }
  };

  const runLoad = async (fetchReferences: () => Promise<string>, focusKey?: string) => {
    if (!cell) return;
    const mine = ++loadSeq.current;
    setDisplayedVersion(mine);
    const live = () => mine === loadSeq.current;
    setBusy(true);
    setResult(null);
    setCellProps(null);
    setLoadedWorldspace(null);
    land.reset();
    world.reset();
    setGeometry({}); setGeoProgress(null); setTexStats(null);
    texStatsLoggedRef.current = '';
    setSelected(null);
    visibility.reset();
    setStatus('Reading placed references…');
    try {
      const raw = await fetchReferences();
      if (!live()) return;
      const parsed = JSON.parse(raw) as CellReferencesResult;
      if (parsed.error) {
        setStatus(parsed.error);
        appendLog('✗ ' + parsed.error);
        return;
      }
      setResult(parsed);
      if (parsed.cellFormKey) {
        void world.loadFor(parsed.cellFormKey, live);
        void land.loadFor(parsed.cellFormKey, live);
        void loadCellProperties(parsed.cellFormKey, live);
      }
      const refs = parsed.references ?? [];
      const focused = focusKey ? refs.find(ref => ref.formKey === focusKey) : undefined;
      if (focused) { pickReference(focused); openReferenceDetails(focused); }
      appendLog(`• loaded ${parsed.cellEditorId || parsed.cellFormKey} -- ${refs.length} reference(s), ${parsed.withModelCount ?? 0} with a model`);

      await streamCellGeometry(cell, refs, geometryCacheRef.current, {
        live, setGeometry, setGeoProgress, setStatus, appendLog, pollTimerRef,
      });
    } catch (e) {
      if (!live()) return;
      const msg = 'Error: ' + (e instanceof Error ? e.message : String(e));
      setStatus(msg);
      appendLog('✗ ' + msg);
    } finally {
      if (live()) setBusy(false);
    }
  };

  const pickItem = (item: CellListItem) => {
    void load(item.formKey);
  };

  const adoptCellTarget = (target: string) => {
    setLS('gizmoPatch', target);
    setPatchPlugin(target);
    gizmoPatchRef.current = target;
    setCatalogToken(token => token + 1);
  };
  const cellListActions = useCellListActions({
    backend: getBackend(),
    cell,
    dialogs: { prompt: askForText, pickPlugin: askForTarget, confirm },
    defaultTarget: patchPlugin || LS('gizmoPatch', 'CellEdits.esp'),
    report: (line, logLine) => { setStatus(line); appendLog(logLine); },
    onChanged: async (formKey, target) => { adoptCellTarget(target); await load(formKey); },
    onDeleted: formKey => {
      setCatalogToken(token => token + 1);
      const typed = cellId.trim() === formKey;
      if (!typed && activeCellKey.current !== formKey) return;
      if (typed) { setCellId(''); setLS('cellId', ''); }
      setResult(null);
    },
    onWorldspaceCreated: (_worldspace, editorId, target) => {
      adoptCellTarget(target);
      setPickMode('grid'); setLS('pickMode', 'grid');
      setWorldspace(editorId); setLS('worldspace', editorId);
      setGridX('0'); setGridY('0');
    },
  });

  const references = result?.references ?? NO_REFERENCES;
  const selectionKeys = useMemo(() => {
    const primary = selected?.formKey ?? null;
    if (!primary) return [];
    const live = new Set(references.filter(r => !layers.isFrozen(r)).map(r => r.formKey));
    const keys = multiKeys.includes(primary) ? multiKeys.filter(k => live.has(k)) : [primary];
    return keys.length > 0 ? keys : [primary];
  }, [selected, multiKeys, references, layers]);
  const selectionSet = useMemo(() => new Set(selectionKeys), [selectionKeys]);
  const selectPendingCopies = (current: CellReferencesResult | null) => {
    const copies = pendingCopies.current;
    const last = copies && current?.references?.find(r => r.formKey === copies[copies.length - 1]);
    if (!copies || !last) return;
    pendingCopies.current = null;
    setMultiKeys(copies);
    setSelected(last);
  };
  useEffect(() => { selectPendingCopies(result); });
  const selectMany = (keys: string[], primaryKey: string | null) => {
    const primary = primaryKey ? references.find(r => r.formKey === primaryKey) ?? null : null;
    setMultiKeys(keys);
    setSelected(primary);
    if (primary) inspector.show('reference');
  };
  const collisionCache = useRef(new Map<string, Promise<CollisionGeo | null>>());
  const loadCollision = useCallback((modelPath: string): Promise<CollisionGeo | null> => {
    const cached = collisionCache.current.get(modelPath);
    if (cached) return cached;
    const c = getCell();
    if (!c?.GetCollisionGeometry) return Promise.resolve(null);
    const pending = c.GetCollisionGeometry(modelPath).then(text => {
      const parsed = JSON.parse(text) as CollisionGeo & { error?: string };
      if (parsed.error) appendLog(`x collision ${modelPath}: ${parsed.error}`);
      return parsed.error ? null : parsed;
    }).catch(e => {
      collisionCache.current.delete(modelPath);
      appendLog(`x collision ${modelPath}: ${errorText(e)}`);
      return null;
    });
    collisionCache.current.set(modelPath, pending);
    return pending;
  }, [appendLog]);
  const failedModelCount = Object.values(geometry).filter(g => 'error' in g).length;

  const typeGroups = useMemo(() => {
    const m = new Map<string, number>();
    for (const r of references) {
      const geo = r.modelPath ? geometry[r.modelPath] : modelPartsOf(r).map(p => geometry[p.modelPath]).find(g => g && 'shapes' in g);
      const kind = cellLayerOf(r, geo);
      m.set(kind, (m.get(kind) ?? 0) + 1);
    }
    return [...m.entries()].sort((a, b) => b[1] - a[1]);
  }, [references, geometry]);

  const hideSelected = (target?: CellPlacedReference | null) => visibility.hideRefs(target ? [target.formKey] : selectionKeys);
  const toggleMarkers = () => toggleType(MARKER_LAYER);

  const choosePatch = async (): Promise<string | null> => {
    const picked = await askForTarget({
      title: 'Save cell edits into',
      description: 'Cell edits made this session are written here.',
      confirmLabel: 'Save into', defaultTarget: LS('gizmoPatch', 'CellEdits.esp'),
    });
    if (!picked) return null;
    const failure = await preparePatchPlugin(getBackend(), picked.target);
    setPatchError(failure);
    if (failure) { appendLog('✗ patch plugin: ' + failure); return null; }
    gizmoPatchRef.current = picked.target;
    setLS('gizmoPatch', picked.target);
    setPatchPlugin(picked.target);
    await refreshEditCounts(picked.target).catch(e => appendLog('✗ edit counts: ' + errorText(e)));
    return picked.target;
  };
  const ensurePatch = async (): Promise<string | null> => gizmoPatchRef.current ?? choosePatch();

  const exclusive = async (run: () => Promise<boolean>, label = 'edit'): Promise<boolean> => {
    if (busyRef.current) { appendLog(`x ${label} ignored -- another edit is running.`); return false; }
    busyRef.current = true;
    try { return await run(); } finally { busyRef.current = false; }
  };

  const reloadReferences = async (select: string | null, from: string | null, reloadRefs = true) => {
    const c = getCell();
    const cellKey = result?.cellFormKey;
    if (!c || !cellKey) return;
    const mine = loadSeq.current;
    const live = () => mine === loadSeq.current;
    if (!reloadRefs) {
      await Promise.all([loadCellProperties(cellKey, live), land.reload(live), world.reload(live)]);
      return;
    }
    const parsed = JSON.parse(await c.GetPlacedReferences(cellKey)) as CellReferencesResult;
    if (mine !== loadSeq.current) return;
    if (parsed.error) { appendLog('✗ ' + parsed.error); return; }
    setResult(parsed);
    setSelected(prev => {
      const follow = prev?.formKey === from || (from === null && select !== null);
      const key = follow ? select : (prev?.formKey ?? null);
      return parsed.references?.find(r => r.formKey === key) ?? null;
    });
    const fetched = await fetchMissingGeometry(c, parsed.references ?? [], geometry, () => mine === loadSeq.current, appendLog);
    if (fetched) setGeometry(prev => ({ ...prev, ...fetched }));
    await Promise.all([loadCellProperties(cellKey, live), land.reload(live), world.reload(live)]);
  };

  const mutate = async (label: string, patch: string, from: string | null,
    act: (c: CellHost) => Promise<string | null>, reloadRefs = true): Promise<string | null> => {
    const c = getCell();
    const backend = getBackend();
    if (!c || !backend) return 'Cell bridge not available.';
    const cellKey = result?.cellFormKey;
    const version = loadSeq.current;
    try {
      const select = await act(c);
      const saveMsg = await backend.SavePlugin(patch, '');
      appendLog(`• ${label} -> ${patch}`);
      if (/error|fail/i.test(saveMsg)) appendLog('✗ save: ' + saveMsg);
      try {
        if (cellKey === activeCellKey.current && version === loadSeq.current)
          await reloadReferences(select, from, reloadRefs);
      } catch (e) {
        appendLog('✗ reload failed: ' + errorText(e));
      }
      return null;
    } catch (e) {
      const message = errorText(e);
      appendLog(`✗ ${label} failed: ` + message);
      return message;
    } finally {
      setRefRevision(r => r + 1);
      await refreshEditCounts(patch).catch(e => appendLog('✗ edit counts: ' + errorText(e)));
    }
  };

  const section = { cell, appendLog, ensurePatch, exclusive, mutate };
  const land = useCellLandSection(section);
  const navmesh = useNavmeshEditor({ ...section, cellKey: result?.cellFormKey, patchPlugin });
  const world = useWorldPropertiesSection({ ...section, onWorldspace: setLoadedWorldspace, confirm });
  const [detailTab, selectDetailTab] = useDetailTab(
    result?.cellFormKey, result?.interior, busy, land.loaded, land.hasLand, loadSeq);
  const landscape = useLandscapeEditor({
    section, land: land.data, gridX: cellProps?.gridX, gridY: cellProps?.gridY, onActivate: () => selectDetailTab('terrain'),
  });
  const relations = useReferenceRelations({ cell, selectedKey: selectionKeys.length === 1 ? selectionKeys[0] : null, revision: refRevision,
    interior: result?.interior === true, references, onSelect: key => pickReference(references.find(r => r.formKey === key) ?? null),
    log: appendLog, onLoadCell: (cellKey, key) => { pendingCopies.current = [key]; setCellId(cellKey); void load(cellKey); } });
  const attachScene = useSceneAttach<CellSceneHost>(useSceneAttach<CellSceneHost>(landscape.attach, navmesh.onSceneReady), relations.attach);

  const editSelected = (label: string, from: string | null,
    act: (c: CellHost, patch: string) => Promise<string | null>): Promise<boolean> => exclusive(async () => {
    const patch = await ensurePatch();
    if (!patch) { appendLog(`x ${label} not saved -- no patch plugin chosen.`); return false; }
    return (await mutate(label, patch, from, c => act(c, patch))) === null;
  }, label);

  const isDisplayedCellCurrent = () => activeCellKey.current === result?.cellFormKey && loadSeq.current === displayedVersion;
  const { place: placeObjects, placeFromDrop } = usePlaceObjects(result?.cellFormKey, editSelected, appendLog, () => busyRef.current, isDisplayedCellCurrent);
  useCellExternalSync({ cellFormKey: result?.cellFormKey, gizmoPatchRef, busyRef, appendLog, reloadReferences, setRefRevision, refreshEditCounts });

  const placeAt = (items: BaseObjectItem[], mode: PlaceMode) => {
    const where = mode === 'origin' ? { x: 0, y: 0, z: 0 } : placementApiRef.current?.viewCentre();
    if (!where) { appendLog(result?.cellFormKey ? 'x place not saved -- the cell view is not ready yet.' : 'x place not saved -- load a cell first.'); return; }
    void placeObjects(makeDragPayload(items).items, where);
  };

  const editReference = async (changes: CellEditChanges, also: CellPairedEdit[] = []): Promise<boolean> => {
    if (!selected) return false;
    const key = selected.formKey;
    return editSelected(`edit ${selected.editorId || key}`, key, async (c, patch) => {
      const reply = JSON.parse(await c.EditPlacedReference(key, patch, also.length ? { ...changes, paired: also } : changes)) as { relocated?: boolean };
      if (reply.relocated) appendLog(`• ${key} moved into another cell`);
      for (const other of also) appendLog(`• updated paired reference ${other.formKey}`);
      return key;
    });
  };

  const undoCompleted = async (c: CellHost, patch: string, keys: string[], op: (key: string) => Promise<unknown>) => {
    let done = 0;
    try {
      for (const key of keys) { await op(key); done++; }
    } catch (e) {
      try {
        for (let i = 0; i < done; i++) await c.UndoCellEdit(patch);
      } catch (u) {
        appendLog('x rollback failed: ' + errorText(u));
      }
      throw e;
    }
  };

  const deleteSelected = async (target?: CellPlacedReference | null) => {
    const keys = target ? [target.formKey] : selectionKeys;
    if (keys.length === 0) return;
    const label = keys.length === 1 ? (target ?? selected)?.editorId || keys[0] : `${keys.length} references`;
    await editSelected(`delete ${label}`, keys.length === 1 ? keys[0] : null, async (c, patch) => {
      await undoCompleted(c, patch, keys, key => c.DeletePlacedReference(key, patch));
      return null;
    });
    setMultiKeys([]);
  };

  const duplicateSelected = async (target?: CellPlacedReference | null) => {
    const keys = target ? [target.formKey] : selectionKeys;
    if (keys.length === 0) return;
    const label = keys.length === 1 ? (target ?? selected)?.editorId || keys[0] : `${keys.length} references`;
    const copies: string[] = [];
    const done = await editSelected(`duplicate ${label}`, keys.length === 1 ? keys[0] : null, async (c, patch) => {
      await undoCompleted(c, patch, keys, async key => {
        const copy = JSON.parse(await c.DuplicatePlacedReference(key, patch, null)) as { newFormKey?: string };
        if (copy.newFormKey) copies.push(copy.newFormKey);
      });
      return keys.length === 1 ? copies[0] ?? null : null;
    });
    if (done && keys.length > 1 && copies.length > 0) pendingCopies.current = copies;
    selectPendingCopies(activeResult.current);
  };

  const stepEdit = async (undo: boolean) => {
    const patch = gizmoPatchRef.current;
    if (!patch || (undo ? editCounts.undo : editCounts.redo) === 0) return;
    const key = selected?.formKey ?? null;
    await exclusive(async () => (await mutate(undo ? 'undo edit' : 'redo edit', patch, key, async c => {
      await (undo ? c.UndoCellEdit(patch) : c.RedoCellEdit(patch));
      return key;
    })) === null);
  };
  useCellUndoShortcuts(() => void stepEdit(true), () => void stepEdit(false));
  useReferenceClipboard({ references, selectionKeys, cellKey: result?.cellFormKey, pastePoint: () => placementApiRef.current?.cursorPoint() ?? placementApiRef.current?.viewCentre(), editSelected, log: appendLog, onPasted: keys => { pendingCopies.current = keys; } });
  const editCellProperties = async (changes: CellPropertyChanges): Promise<string | null> => {
    const cellKey = result?.cellFormKey;
    if (!cellKey) return 'Load a cell first.';
    let failure: string | null = 'Another edit is running.';
    await exclusive(async () => {
      const patch = await ensurePatch();
      if (!patch) {
        appendLog('x set cell properties not saved -- no patch plugin chosen.');
        failure = 'No patch plugin chosen.';
        return false;
      }
      failure = await mutate(`set ${Object.keys(changes).join(', ')}`, patch, null, async c => {
        await c.SetCellProperties(cellKey, patch, changes);
        return null;
      }, false);
      return failure === null;
    });
    return failure;
  };

  const moveCellGrid = async (gridX: number, gridY: number): Promise<string | null> => {
    const cellKey = result?.cellFormKey;
    if (!cellKey) return 'Load a cell first.';
    let failure: string | null = 'Another edit is running.';
    await exclusive(async () => {
      const patch = await ensurePatch();
      if (!patch) { failure = 'No patch plugin chosen.'; return false; }
      failure = await mutate(`move cell to grid ${gridX}, ${gridY}`, patch, null, async c => {
        await c.MoveCellToGrid(cellKey, patch, gridX, gridY);
        return null;
      });
      return failure === null;
    });
    return failure;
  };

  const createLayer = async (editorId: string): Promise<string | null> => {
    let failure: string | null = 'Another edit is running.';
    await exclusive(async () => {
      const patch = await ensurePatch();
      if (!patch) { failure = 'No patch plugin chosen.'; return false; }
      const keep = selected?.formKey ?? null;
      failure = await mutate(`create layer ${editorId}`, patch, keep, async () => {
        const raw = await getBackend()?.CreateRecord(patch, 'LAYR', { schema: true, editorId });
        let created: { formKey?: string } | undefined;
        try { created = (typeof raw === 'string' ? JSON.parse(raw) : raw) as { formKey?: string } | undefined; } catch { created = undefined; }
        if (!created?.formKey) throw new Error(typeof raw === 'string' ? raw : 'Layer was not created.');
        layers.remember(created.formKey, editorId);
        return keep;
      });
      return failure === null;
    });
    return failure;
  };

  const assignLayer = async (layer: string | null): Promise<void> => { await editReference({ layer }); };

  const commitTransforms = useCellTransformCommit({
    getCell, getBackend, activeCellKey, loadSeq, activeResult, busyRef, appendLog, exclusive, ensurePatch,
    refreshEditCounts, setResult, setSelected, setRefRevision, reloadReferences: () => reloadReferences(null, null),
  });
  const moveEnd = useCallback((ref: CellPlacedReference) => commitTransforms([ref]), [commitTransforms]);

  const popoutActions: CellPopoutActions = {
    select: pickReference,
    hide: ref => hideSelected(ref),
    unhideAll,
    toggleMarkers,
    remove: ref => void deleteSelected(ref),
    duplicate: ref => void duplicateSelected(ref),
    details: openReferenceDetails,
    move: moveEnd,
    drop: placeFromDrop,
    log: appendLog,
  };
  const { popped, dockBack } = useCellPopoutHost({
    cellKey: result?.cellFormKey ?? null,
    loadVersion: displayedVersion,
    isCurrent: isDisplayedCellCurrent,
    references,
    lighting: result?.lighting ?? null,
    hiddenTypes,
    hiddenRefs: viewHiddenRefs,
    selectedKey: selected?.formKey ?? null,
  }, popoutActions);

  const toggleBrowser = () => {
    setBrowserOpen(prev => {
      const next = !prev;
      setLS('browserOpen', next ? '1' : '0');
      return next;
    });
  };

  const toggleTools = () => {
    setToolsOpen(prev => {
      const next = !prev;
      setLS('toolsOpen', next ? '1' : '0');
      return next;
    });
  };

  const gridColumns = [
    browserOpen ? `${sidebarWidth}px 6px` : null,
    'minmax(0, 1fr)',
    toolsOpen ? 'clamp(300px, 24vw, 380px)' : null,
    selected && inspector.open ? `${inspector.width}px` : null,
  ].filter(Boolean).join(' ');

  const modalContent = (
    <div className={`papyrus-modal glass-panel cell-studio-modal${standalone ? ' cell-studio-standalone' : ''}`}>
      <CellStudioHeader
        result={result}
        worldspace={loadedWorldspace}
        referenceCount={references.length}
        patch={patchPlugin}
        patchError={patchError}
        patchWarning={previsWarningText}
        onChoosePatch={() => void choosePatch()}
        browser={{ open: browserOpen, toggle: toggleBrowser }}
        tools={{ open: toolsOpen, toggle: toggleTools }}
        drawer={drawer}
        popped={popped}
        onDockBack={dockBack}
        onError={setStatus}
        onClose={onClose}
      />

      {unavailable && <div className="papyrus-warn">Cell bridge not available -- run the desktop app (not the browser dev server).</div>}
      {!unavailable && noEnv && (
        <div className="papyrus-warn">
          No modlist loaded yet -- click <strong>Load Game / Mods</strong> first, then come back here.
        </div>
      )}

      <div className="papyrus-body cell-body cell-studio-body" style={{ gridTemplateColumns: gridColumns }}>
        {browserOpen && (
          <>
            <div className="papyrus-form cell-sidebar cell-browser-sidebar">
              <CellBrowserPane
                pickMode={pickMode}
                onPickMode={mode => { setPickMode(mode); setLS('pickMode', mode); }}
                cellId={cellId}
                onCellId={setCellId}
                activeCellFormKey={result?.cellFormKey ?? null}
                catalog={catalog}
                kindFilter={kindFilter}
                onKindFilter={setKindFilter}
                worldspaceFilter={worldspaceFilter}
                onWorldspaceFilter={setWorldspaceFilter}
                pluginFilter={pluginFilter}
                onPluginFilter={setPluginFilter}
                sortBy={sortBy}
                onSortBy={setSortBy}
                worldspace={worldspace}
                onWorldspace={setWorldspace}
                wsMatches={wsMatches}
                wsLoading={!noEnv && !!cell && pickMode === 'grid' && wsLoading}
                gridX={gridX}
                gridY={gridY}
                onGridX={setGridX}
                onGridY={setGridY}
                busy={busy}
                unavailable={unavailable}
                noEnv={noEnv}
                onLoad={() => void load()}
                onLoadGrid={() => void loadGrid()}
                onCreate={() => void createExteriorCell()}
                onPickItem={pickItem}
                onCellMenu={(item, x, y) => setCellMenu({ item, x, y })}
                refreshToken={catalogToken}
              />
            </div>

            <CellSidebarResizer width={sidebarWidth} viewportWidth={viewportWidth} onResize={setSidebarPref} onCommit={saveSidebarWidth} />
          </>
        )}

        <div className="papyrus-output nif-view-output cell-studio-stage">
          <CellProgressBanner progress={geoProgress} status={status} busy={busy} />
          {navmesh.panel}
          {result
            ? <CellViewportStage
                popped={popped}
                onDockBack={dockBack}
                references={references}
                geometry={geometry}
                lighting={result.lighting}
                skyData={skyData}
                lightSettings={lightSettings}
                loadTexture={loadCellTexture}
                hiddenTypes={hiddenTypes}
                hiddenRefs={viewHiddenRefs}
                selectedKey={selected?.formKey ?? null}
                onSelect={navmesh.active ? undefined : pickReference}
                onHideSelected={hideSelected}
                onUnhideAll={unhideAll}
                onToggleMarkers={toggleMarkers}
                onDeleteSelected={navmesh.active ? undefined : () => void deleteSelected()} onDuplicateSelected={navmesh.active ? undefined : () => void duplicateSelected()}
                onMoveEnd={moveEnd}
                selectedKeys={selectionSet}
                onSelectMany={navmesh.active ? undefined : selectMany}
                onTransformEnd={commitTransforms}
                cellGrid={cellProps && cellProps.gridX != null && cellProps.gridY != null ? { x: cellProps.gridX, y: cellProps.gridY } : null}
                waterHeight={typeof cellProps?.values.WaterHeight === 'number' ? cellProps.values.WaterHeight : null}
                loadCollision={loadCollision}
                worldspace={loadedWorldspace} loadTerrain={loadWorldTerrain} onShowNavmesh={navmesh.setShown}
                loadNeighbours={busy || !cell ? undefined : neighbourSource}
                onReferenceDoubleClick={navmesh.active ? undefined : openReferenceDetails} onNeighbourReferenceOpen={openNeighbourReference}
                onTextureStats={onTextureStats}
                placementApiRef={placementApiRef}
                onPlaceDrop={placeFromDrop} onDropLog={appendLog}
                previewItem={previewItem}
                onSceneReady={attachScene}
              />
            : (
              <div className="nif-view-empty">
                {unavailable ? 'Cell bridge unavailable.'
                  : noEnv ? 'Load a modlist first, then pick a cell from the list.'
                  : pickMode === 'grid' ? 'Pick a worldspace, enter its grid X/Y, and press Load Cell.'
                  : 'Pick any cell from the browser on the left, or paste a FormKey/EditorID and press Load Cell.'}
              </div>
            )}
          <ContentDrawer
            drawer={drawer}
            activePlugin={patchPlugin || undefined}
            onPlace={placeAt}
            onPreview={setPreviewItem}
            onDragStart={count => appendLog(dragStartLine(count))}
          />
        </div>

        {toolsOpen && (
          <div className="papyrus-form cell-sidebar cell-tools-dock">
            <div className="cell-sidebar-tabs">
              <button className={`cell-sidebar-tab${sidebarTab === 'info' ? ' active' : ''}`} onClick={() => setSidebarTab('info')}>
                <Info size={13} /> Info
              </button>
              <button className={`cell-sidebar-tab${sidebarTab === 'layers' ? ' active' : ''}`} onClick={() => setSidebarTab('layers')}>
                <Layers size={13} /> Layers
              </button>
              <button className={`cell-sidebar-tab${sidebarTab === 'refs' ? ' active' : ''}`} onClick={() => setSidebarTab('refs')}>
                <List size={13} /> Refs
              </button>
              <button
                className={`cell-sidebar-tab${sidebarTab === 'log' ? ' active' : ''}`}
                onClick={() => { setSidebarTab('log'); setUnseen(null); }}
              >
                <ScrollText size={13} /> Log ({log.length})
                {unseen && <span className={`cell-sidebar-tab-dot ${unseen}`} title={unseen === 'error' ? 'Something failed' : 'Something needs attention'} />}
              </button>
            </div>

            {sidebarTab === 'info' && (
              <div className="cell-sidebar-pane">
                {result ? (
                  <div className="cell-stats">
                    <div className="cell-stat"><span>Cell</span><strong>{result.cellEditorId || result.cellFormKey}</strong></div>
                    {result.cellName && <div className="cell-stat"><span>Name</span><strong>{result.cellName}</strong></div>}
                    {loadedWorldspace && <div className="cell-stat"><span>Worldspace</span><strong>{loadedWorldspace}</strong></div>}
                    <div className="cell-stat"><span>Interior</span><strong>{result.interior ? 'Yes' : 'No'}</strong></div>
                    <div className="cell-stat"><span>References</span><strong>{result.referenceCount ?? references.length}</strong></div>
                    <div className="cell-stat"><span>With model</span><strong>{result.withModelCount ?? 0}</strong></div>
                    {failedModelCount > 0 && (
                      <div className="cell-stat cell-stat-warn"><span>Meshes unavailable</span><strong>{failedModelCount}</strong></div>
                    )}
                  </div>
                ) : (
                  <div className="cell-suggest-empty">Load a cell to inspect its properties, terrain, worldspace, and layers.</div>
                )}

                {result && <CellDetailTabs active={detailTab} onSelect={selectDetailTab} />}
                {detailTab === 'cell' && cellProps && (
                  <CellPropertiesPanel properties={cellProps} onEdit={editCellProperties} onMoveGrid={moveCellGrid} />
                )}
                {result && detailTab === 'terrain' && (
                  <>
                    {land.element
                      ?? <div className="cell-suggest-empty">{land.loadError ?? (land.loaded ? 'This cell has no terrain.' : 'Loading terrain…')}</div>}
                    {land.element && land.loadError && <div className="papyrus-warn">{land.loadError}</div>}
                    {land.element && landscape.element}
                  </>
                )}
                {result && detailTab === 'world' && (world.element
                  ?? <div className="cell-suggest-empty">{world.settled ? 'This cell is not in a worldspace.' : 'Loading worldspace…'}</div>)}

                {result && detailTab === 'tools' && (
                  <CellToolsPanel host={cell} cellKey={result.cellFormKey} plugin={patchPlugin || undefined} selected={selected} patchPlugin={patchPlugin} edit={editSelected} appendLog={appendLog} placement={placementApiRef} />
                )}

                {texStats && (texStats.resolveFail > 0 || texStats.decodeFail > 0) && (
                  <div className="cell-hidden-bar" title={texStats.firstFailure ?? undefined}>
                    <span>
                      <AlertTriangle size={12} /> {texStats.resolveFail + texStats.decodeFail} texture
                      {texStats.resolveFail + texStats.decodeFail === 1 ? '' : 's'} missing
                      {texStats.ok > 0 ? ` (${texStats.ok} loaded)` : ''}
                    </span>
                    <div className="cell-hidden-actions">
                      <button className="papyrus-copy" onClick={() => setSidebarTab('log')}>Details</button>
                    </div>
                  </div>
                )}

                {(hiddenRefs.size > 0 || history.undo.length > 0 || history.redo.length > 0) && (
                  <div className="cell-hidden-bar">
                    <span>{hiddenRefs.size > 0 ? `${hiddenRefs.size} mesh${hiddenRefs.size === 1 ? '' : 'es'} hidden` : ''}</span>
                    <div className="cell-hidden-actions">
                      <button className="papyrus-copy" onClick={visibility.undo} disabled={history.undo.length === 0} title="Undo last hide/show">
                        Undo
                      </button>
                      <button className="papyrus-copy" onClick={visibility.redo} disabled={history.redo.length === 0} title="Redo last hide/show">
                        Redo
                      </button>
                      {hiddenRefs.size > 0 && <button className="papyrus-copy" onClick={unhideAll}>Unhide all <kbd>Alt+Shift+1</kbd></button>}
                    </div>
                  </div>
                )}

                {detailTab === 'view' && (<>
                  <div className="cell-legend">
                    <div><span className="cell-swatch cell-swatch-mesh" /> resolved mesh</div>
                    <div><span className="cell-swatch cell-swatch-nomodel" /> no model (actor/trap)</div>
                    <div><span className="cell-swatch cell-swatch-failed" /> mesh unavailable</div>
                  </div>
                  <div className="cell-hotkeys">
                    {CELL_VIEW_HOTKEYS.map(h => <div key={h.keys}><kbd>{h.keys}</kbd> {h.action}</div>)}
                  </div>
                  <div className="nif-view-hint">Drag to orbit · scroll to zoom · right-drag to pan · Shift+drag to box select</div>
                </>)}
              </div>
            )}
            {sidebarTab === 'layers' && (
              <div className="cell-sidebar-pane">
                <CellLayersPanel typeGroups={typeGroups} hiddenTypes={hiddenTypes} onToggleType={toggleType} onShowAllTypes={showAllTypes} settings={lightSettings} onSettingsChange={setLightSettings} />
                <CellSkyPanel data={skyData} interior={result?.interior === true} settings={lightSettings} onSettingsChange={setLightSettings} />
                <CellRecordLayers state={layers} selected={selected} onCreate={createLayer} onAssign={assignLayer} />
              </div>
            )}
            {sidebarTab === 'refs' && (
              <div className="cell-sidebar-pane">
                <CellReferenceList references={references} selectedKey={selected?.formKey ?? null} onSelect={pickReference} />
              </div>
            )}
            {sidebarTab === 'log' && <CellLogPane log={log} onClear={() => setLog([])} />}
            {selected && <SelectedSummary reference={selected} open={inspector.open} onShow={() => inspector.show('reference')} />}
            {relations.element}
          </div>
        )}

        <ReferenceInspectorDock
          selected={selected}
          inspector={inspector}
          refRevision={refRevision}
          viewportWidth={viewportWidth}
          onHide={() => hideSelected()}
          onDeselect={() => setSelected(null)}
          edit={{ patchChosen: patchPlugin !== '', onChoosePatch: () => void choosePatch(),
            canUndo: editCounts.undo > 0,
            canRedo: editCounts.redo > 0,
            onEdit: editReference,
            onDelete: () => void deleteSelected(),
            onDuplicate: () => void duplicateSelected(),
            onUndoEdit: () => void stepEdit(true),
            onRedoEdit: () => void stepEdit(false),
          }}
        />
      </div>
    </div>
  );

  const content = (
    <>{modalContent}{cellMenu && <CellListMenu menu={cellMenu} actions={cellListActions} busy={busy} onClose={() => setCellMenu(null)} />}</>
  );

  if (standalone) return content;
  return <div className="papyrus-overlay cell-studio-overlay">{content}</div>;
}
