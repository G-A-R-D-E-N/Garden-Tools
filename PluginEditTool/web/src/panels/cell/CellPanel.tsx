import { useCallback, useEffect, useLayoutEffect, useMemo, useRef, useState } from 'react';
import { useDialogs } from '../../core/useDialogs';
import { Boxes, X, Play, AlertTriangle, Search, Info, Layers, ScrollText, Package } from 'lucide-react';
import { getCell, getBackend, type CellEditChanges, type CellHost, type CellPlacedReference, type CellPropertiesResult, type CellPropertyChanges, type CellReferencesResult, type CellSearchHit } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { CellPlacementApi, CellTextureStats } from './viewport/CellViewport';
import CellViewportStage from './viewport/CellViewportStage';
import { formatTextureReport, loadCellTexture } from './viewport/cellTextureLoad';
import type { PlaceMode } from '../../assetBrowser/AssetBrowser';
import ContentDrawer from '../../assetBrowser/drawer/ContentDrawer';
import { useDrawerState } from '../../assetBrowser/drawer/useDrawerState';
import { makeDragPayload } from '../../assetBrowser/placement/dragPayload';
import type { BaseObjectItem } from '../../assetBrowser/placement/baseObjects';
import { usePlaceObjects } from './patch/usePlaceObjects';
import { fetchMissingGeometry, referenceModelPaths, type CellGeoMap } from './viewport/cellGeometry';
import { dragStartLine } from './patch/dropDiagnostics';
import CellLogPane from './status/CellLogPane';
import { formatCellTimings, logSeverity, raiseSeverity, type CellBatchTimings, type LogSeverity } from './status/cellLog';
import CellPatchPicker from './patch/CellPatchPicker';
import CellPropertiesPanel, { CellLayersPanel } from './edit/CellPropertiesPanel';
import CellDetailTabs from './CellDetailTabs';
import { useDetailTab } from './cellDetailTab';
import useCellLandSection from './edit/useCellLandSection';
import useWorldPropertiesSection from './edit/useWorldPropertiesSection';
import CellProgressBanner from './status/CellProgressBanner';
import CellSidebarResizer from './CellSidebarResizer';
import { useViewportWidth } from './viewport/useViewportWidth';
import { useLightingSettings } from './viewport/cellLighting';
import { clampSidebarWidth, loadSidebarWidth, saveSidebarWidth } from '../../util/cellSidebar';
import { ReferenceInspectorDock, SelectedSummary } from './references/ReferenceInspector';
import { useReferenceInspector } from './references/useReferenceInspector';
import { referenceHasScripts } from './references/useReferenceData';
import { usePrewarmBaseObjects } from '../../assetBrowser/placement/prewarmBaseObjects';
import { cellLayerOf, MARKER_LAYER } from '../../util/cellLayer';
import { parseCellGridCoordinate } from '../../util/cellGrid';
import { pushHistory, redoHistory, undoHistory, type UndoHistory } from '../../util/undoHistory';
import { useCellEditCounts } from './edit/useCellEditCounts';
import { preparePatchPlugin } from './patch/cellPatchTarget';
import { useCellUndoShortcuts } from './patch/useCellUndoShortcuts';
import { useCellExternalSync } from './patch/useCellExternalSync';
import { useCellPopoutHost, type CellPopoutActions } from '../../popout/useCellPopoutHost';

import '../papyrus/PapyrusPanel.css';
import '../nif/NifPanel.css';
import './CellPanel.css';
import type { GeoProgress } from './status/geoProgress';

const LS = (k: string, d: string) => localStorage.getItem('cell.' + k) ?? d;
const setLS = (k: string, v: string) => localStorage.setItem('cell.' + k, v);
const NO_REFERENCES: CellPlacedReference[] = [];

export default function CellPanel({ onClose }: { onClose: () => void }) {
  const { pickPlugin: askForTarget } = useDialogs();
  const [cellId, setCellId] = useState(() => LS('cellId', ''));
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
  const [log, setLog] = useState<string[]>([]);


  const [sidebarTab, setSidebarTab] = useState<'info' | 'layers' | 'log'>('info');
  const [lightSettings, setLightSettings] = useLightingSettings();
  const drawer = useDrawerState();
  usePrewarmBaseObjects();
  const [previewItem, setPreviewItem] = useState<BaseObjectItem | null>(null);
  const [unseen, setUnseen] = useState<LogSeverity | null>(null);
  const [sidebarPref, setSidebarPref] = useState(() => loadSidebarWidth());
  const viewportWidth = useViewportWidth();
  const sidebarWidth = clampSidebarWidth(sidebarPref, viewportWidth);


  const [selected, setSelected] = useState<CellPlacedReference | null>(null);
  const [refRevision, setRefRevision] = useState(0);
  const inspector = useReferenceInspector(viewportWidth);
  const pickReference = (ref: CellPlacedReference | null) => { setSelected(ref); if (ref) inspector.show('reference'); };
  const openReferenceDetails = (ref: CellPlacedReference) => {
    setSelected(ref);
    void referenceHasScripts(ref.formKey).then(has => inspector.show(has ? 'scripts' : 'reference'));
  };
  const [hiddenTypes, setHiddenTypes] = useState<Set<string>>(new Set());
  const [hiddenRefs, setHiddenRefs] = useState<Set<string>>(new Set());





  type VisSnapshot = { types: Set<string>; refs: Set<string> };
  const [history, setHistory] = useState<UndoHistory<VisSnapshot>>({ undo: [], redo: [] });

  const snapshotVisibility = (): VisSnapshot => ({ types: new Set(hiddenTypes), refs: new Set(hiddenRefs) });
  const pushUndo = () => {
    const snap = snapshotVisibility();
    setHistory(h => pushHistory(h, snap));
  };
  const applySnapshot = (s: VisSnapshot) => { setHiddenTypes(s.types); setHiddenRefs(s.refs); };
  const undoVisibility = () => {
    const prev = history.undo.at(-1);
    if (!prev) return;
    const cur = snapshotVisibility();
    setHistory(h => undoHistory(h, cur));
    applySnapshot(prev);
  };
  const redoVisibility = () => {
    const next = history.redo.at(-1);
    if (!next) return;
    const cur = snapshotVisibility();
    setHistory(h => redoHistory(h, cur));
    applySnapshot(next);
  };
  const resetVisibilityHistory = () => setHistory({ undo: [], redo: [] });





  const [pluginCount, setPluginCount] = useState<number | null>(null);






  const [matches, setMatches] = useState<CellSearchHit[] | null>(null);
  const [matchesLoading, setMatchesLoading] = useState(false);
  const searchSeq = useRef(0);
  const loadSeq = useRef(0);
  const [displayedVersion, setDisplayedVersion] = useState(0);




  const [geoProgress, setGeoProgress] = useState<GeoProgress | null>(null);





  const [texStats, setTexStats] = useState<CellTextureStats | null>(null);
  const texStatsLoggedRef = useRef('');
  const placementApiRef = useRef<CellPlacementApi | null>(null);
  const sidebarTabRef = useRef(sidebarTab);
  useLayoutEffect(() => { sidebarTabRef.current = sidebarTab; }, [sidebarTab]);

  const cell = getCell();
  const unavailable = !cell;

  const appendLog = useCallback((line: string) => {
    setLog(prev => [`[${new Date().toLocaleTimeString()}] ${line}`, ...prev].slice(0, 200));
    if (sidebarTabRef.current !== 'log') setUnseen(prev => raiseSeverity(prev, logSeverity(line)));
  }, []);

  const gizmoPatchRef = useRef<string | null>(null);
  const [patchPlugin, setPatchPlugin] = useState(() => LS('gizmoPatch', ''));
  const [patchError, setPatchError] = useState<string | null>(null);
  const busyRef = useRef(false);
  const { editCounts, refreshEditCounts } = useCellEditCounts(result?.cellFormKey, gizmoPatchRef, appendLog, () => setPatchPlugin(''));

  const onTextureStats = useCallback((s: CellTextureStats) => {
    setTexStats(s);
    const failed = s.resolveFail + s.decodeFail;
    const details = formatTextureReport(s.report);
    if (failed === 0 && s.noPath === 0 && details.length === 0) return;
    const line = `Textures: ${s.ok} loaded, ${s.resolveFail} not found, ${s.decodeFail} failed to decode, `
      + `${s.noPath} shape${s.noPath === 1 ? '' : 's'} with no texture path`
      + (s.firstFailure ? `. First failure: ${s.firstFailure}` : '');
    const key = [`${s.resolveFail}|${s.decodeFail}|${s.noPath}|${s.firstFailure ?? ''}`, ...details].join('\n');
    if (texStatsLoggedRef.current === key) return;
    texStatsLoggedRef.current = key;
    appendLog(`${failed > 0 ? '⚠' : 'ℹ'} ${line}`);
    for (const d of details) appendLog(`    ${d}`);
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




  useEffect(() => {
    if (!cell || noEnv) { searchSeq.current++; return; }
    const mySeq = ++searchSeq.current;
    const t = setTimeout(async () => {
      setMatchesLoading(true);
      try {
        const raw = await cell.SearchCells(cellId.trim(), 30);
        if (searchSeq.current !== mySeq) return;
        setMatches(JSON.parse(raw) as CellSearchHit[]);
      } catch (e) {
        if (searchSeq.current === mySeq) { setMatches([]); setStatus('Could not search cells: ' + errorText(e)); }
      } finally {
        if (searchSeq.current === mySeq) setMatchesLoading(false);
      }
    }, 250);
    return () => clearTimeout(t);
  }, [cellId, cell, noEnv]);






  const [pickMode, setPickMode] = useState<'cell' | 'grid'>(() => (LS('pickMode', 'cell') === 'grid' ? 'grid' : 'cell'));
  const [worldspace, setWorldspace] = useState(() => LS('worldspace', ''));
  const [wsMatches, setWsMatches] = useState<CellSearchHit[] | null>(null);
  const [wsLoading, setWsLoading] = useState(false);
  const [gridX, setGridX] = useState(() => LS('gridX', '0'));
  const [gridY, setGridY] = useState(() => LS('gridY', '0'));
  const wsSeq = useRef(0);

  useEffect(() => {
    if (!cell || noEnv || pickMode !== 'grid') { wsSeq.current++; return; }
    const mySeq = ++wsSeq.current;
    const t = setTimeout(async () => {
      setWsLoading(true);
      try {
        const raw = await cell.SearchWorldspaces(worldspace.trim(), 100);
        if (wsSeq.current !== mySeq) return;
        setWsMatches(JSON.parse(raw) as CellSearchHit[]);
      } catch (e) {
        if (wsSeq.current === mySeq) { setWsMatches([]); setStatus('Could not search worldspaces: ' + errorText(e)); }
      } finally {
        if (wsSeq.current === mySeq) setWsLoading(false);
      }
    }, 250);
    return () => clearTimeout(t);
  }, [worldspace, cell, noEnv, pickMode]);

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

  const loadGrid = async (wsOverride?: string) => {
    const ws = (wsOverride ?? worldspace).trim();
    const x = parseCellGridCoordinate(gridX);
    const y = parseCellGridCoordinate(gridY);
    if (!cell || !ws || x === null || y === null) return;
    setLS('worldspace', ws);
    setLS('gridX', String(x));
    setLS('gridY', String(y));
    await runLoad(() => cell.GetPlacedReferencesAtGrid(ws, x, y));
  };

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

  const runLoad = async (fetchReferences: () => Promise<string>) => {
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
    setGeometry({});
    setGeoProgress(null);
    setTexStats(null);
    texStatsLoggedRef.current = '';
    setSelected(null);
    setHiddenTypes(new Set());
    setHiddenRefs(new Set());
    resetVisibilityHistory();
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
      appendLog(`• loaded ${parsed.cellEditorId || parsed.cellFormKey} -- ${refs.length} reference(s), ${parsed.withModelCount ?? 0} with a model`);



      const uniqueModels = referenceModelPaths(refs);
      if (uniqueModels.length === 0) { setStatus('Loaded -- no placeable meshes in this cell.'); return; }

      setStatus(`Resolving + converting ${uniqueModels.length} unique mesh(es)…`);
      setGeoProgress({ done: 0, total: uniqueModels.length });
      let polling = true;
      const pollTimer = setInterval(async () => {
        try {
          const raw = await cell.GetGeometryBatchProgress();
          if (polling && live()) setGeoProgress(JSON.parse(raw) as GeoProgress);
        } catch {  }
      }, 200);
      let geoRaw: string;
      try {
        geoRaw = await cell.GetGeometryBatch(JSON.stringify(uniqueModels));
      } finally {
        clearInterval(pollTimer);
        polling = false;
        if (live()) setGeoProgress(null);
      }
      if (!live()) return;
      const geoParsed = JSON.parse(geoRaw) as { count?: number; geometry?: CellGeoMap; error?: string; timings?: CellBatchTimings };
      if (geoParsed.error) {
        appendLog('✗ geometry batch: ' + geoParsed.error);
        setStatus('Loaded references, but geometry batch failed: ' + geoParsed.error);
        return;
      }
      const geoMap = geoParsed.geometry ?? {};
      setGeometry(geoMap);
      const failed = Object.values(geoMap).filter(g => 'error' in g).length;
      const ok = uniqueModels.length - failed;
      appendLog(`• geometry: ${ok}/${uniqueModels.length} mesh(es) resolved, ${failed} failed`);
      if (geoParsed.timings) appendLog(formatCellTimings(geoParsed.timings));
      setStatus(failed > 0
        ? `Loaded ${refs.length} reference(s). ${ok}/${uniqueModels.length} unique meshes resolved -- ${failed} unavailable (see markers).`
        : `Loaded ${refs.length} reference(s), all ${ok} unique mesh(es) resolved.`);
    } catch (e) {
      if (!live()) return;
      const msg = 'Error: ' + (e instanceof Error ? e.message : String(e));
      setStatus(msg);
      appendLog('✗ ' + msg);
    } finally {
      if (live()) setBusy(false);
    }
  };

  const pickMatch = (hit: CellSearchHit) => {
    setCellId(hit.FormKey);
    load(hit.FormKey);
  };

  const references = result?.references ?? NO_REFERENCES;
  const failedModelCount = Object.values(geometry).filter(g => 'error' in g).length;

  const typeGroups = useMemo(() => {
    const m = new Map<string, number>();
    for (const r of references) {
      const geo = r.modelPath ? geometry[r.modelPath] : (r.scolParts ?? []).map(p => geometry[p.modelPath]).find(g => g && 'shapes' in g);
      const kind = cellLayerOf(r, geo);
      m.set(kind, (m.get(kind) ?? 0) + 1);
    }
    return [...m.entries()].sort((a, b) => b[1] - a[1]);
  }, [references, geometry]);

  const toggleType = (t: string) => {
    pushUndo();
    setHiddenTypes(prev => {
      const next = new Set(prev);
      if (next.has(t)) next.delete(t); else next.add(t);
      return next;
    });
  };
  const showAllTypes = () => { pushUndo(); setHiddenTypes(new Set()); };


  const hideSelected = (target = selected) => {
    if (!target) return;
    pushUndo();
    setHiddenRefs(prev => new Set(prev).add(target.formKey));
  };
  const unhideAll = () => { pushUndo(); setHiddenRefs(new Set()); };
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
  const world = useWorldPropertiesSection({ ...section, onWorldspace: setLoadedWorldspace });
  const [detailTab, selectDetailTab] = useDetailTab(
    result?.cellFormKey, result?.interior, busy, land.loaded, land.hasLand, loadSeq);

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

  const editReference = async (changes: CellEditChanges): Promise<boolean> => {
    if (!selected) return false;
    const key = selected.formKey;
    return editSelected(`edit ${selected.editorId || key}`, key, async (c, patch) => {
      const reply = JSON.parse(await c.EditPlacedReference(key, patch, changes)) as { relocated?: boolean };
      if (reply.relocated) appendLog(`• ${key} moved into another cell`);
      return key;
    });
  };

  const deleteSelected = async (target = selected) => {
    if (!target) return;
    const key = target.formKey;
    await editSelected(`delete ${target.editorId || key}`, key, async (c, patch) => {
      await c.DeletePlacedReference(key, patch);
      return null;
    });
  };

  const duplicateSelected = async (target = selected) => {
    if (!target) return;
    const key = target.formKey;
    await editSelected(`duplicate ${target.editorId || key}`, key, async (c, patch) => {
      const copy = JSON.parse(await c.DuplicatePlacedReference(key, patch, null)) as { newFormKey?: string };
      return copy.newFormKey ?? null;
    });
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

  const moveEnd = useCallback(async (ref: CellPlacedReference) => {
    const c = getCell();
    const backend = getBackend();
    if (!c || !backend) return;
    const cellKey = activeCellKey.current;
    const version = loadSeq.current;
    const original = activeResult.current?.references?.find(item => item.formKey === ref.formKey);
    if (!original) return;
    if (busyRef.current) { appendLog('x move not saved -- another edit is running.'); return; }
    const moved = await exclusive(async () => {
      const patch = await ensurePatch();
      if (!patch) { appendLog('x move not saved -- no patch plugin chosen.'); return false; }
      if (activeCellKey.current !== cellKey || loadSeq.current !== version) return false;
      let applied = false;
      try {
        const msg = await c.SetPlacedReferenceTransform(
          ref.formKey, patch,
          ref.position.x, ref.position.y, ref.position.z,
          ref.rotation.x, ref.rotation.y, ref.rotation.z);
        if (/error|fail|invalid|could not|choose/i.test(msg)) { appendLog(`✗ move: ${msg}`); return false; }
        applied = true;
        const saveMsg = await backend.SavePlugin(patch, '');
        appendLog(`• moved ${ref.editorId || ref.formKey} -> ${patch}`);
        if (/error|fail/i.test(saveMsg)) throw new Error(saveMsg);
      } catch (e) {
        appendLog('✗ move failed: ' + (e instanceof Error ? e.message : String(e)));
        if (applied) {
          try {
            const restored = await c.SetPlacedReferenceTransform(original.formKey, patch,
              original.position.x, original.position.y, original.position.z,
              original.rotation.x, original.rotation.y, original.rotation.z);
            if (/error|fail|invalid|could not|choose/i.test(restored)) throw new Error(restored, { cause: e });
          } catch (restoreError) {
            appendLog('✗ Could not restore the unsaved move. Reload or discard the patch before continuing: ' + errorText(restoreError));
          }
        }
        return false;
      } finally {
        await refreshEditCounts(patch).catch(e => appendLog('✗ edit counts: ' + errorText(e)));
      }
      return true;
    });
    if (!moved || activeCellKey.current !== cellKey || loadSeq.current !== version) return;

    setResult(prev => prev && prev.cellFormKey === cellKey ? {
      ...prev, references: prev.references?.map(item => item.formKey === ref.formKey
        ? { ...item, position: { ...ref.position }, rotation: { ...ref.rotation } } : item),
    } : prev);

    setSelected(prev => prev && prev.formKey === ref.formKey
      ? { ...prev, position: { ...ref.position }, rotation: { ...ref.rotation } }
      : prev);
    setRefRevision(r => r + 1);
  }, []);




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
    hiddenRefs,
    selectedKey: selected?.formKey ?? null,
  }, popoutActions);

  return (
    <div className="papyrus-overlay">
      <div className="papyrus-modal glass-panel nif-modal-wide">
        <div className="papyrus-header">
          <span className="papyrus-title"><Boxes size={16} /> Cell Viewer</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {unavailable && <div className="papyrus-warn">Cell bridge not available -- run the desktop app (not the browser dev server).</div>}
        {!unavailable && noEnv && (
          <div className="papyrus-warn">
            No modlist loaded yet -- click <strong>Load Env</strong> or <strong>Open MO2</strong> in the Explorer sidebar first, then come back here.
          </div>
        )}

        <div className="papyrus-body cell-body" style={{ gridTemplateColumns: `${sidebarWidth}px 6px minmax(0, 1fr)${selected && inspector.open ? ` ${inspector.width}px` : ''}` }}>
          <div className="papyrus-form cell-sidebar">
            <div className="cell-sidebar-tabs">
              <button
                className={`cell-sidebar-tab${sidebarTab === 'info' ? ' active' : ''}`}
                onClick={() => setSidebarTab('info')}
              >
                <Info size={13} /> Info
              </button>
              <button className={`cell-sidebar-tab${sidebarTab === 'layers' ? ' active' : ''}`} onClick={() => setSidebarTab('layers')}>
                <Layers size={13} /> Layers
              </button>
              <button
                className={`cell-sidebar-tab${sidebarTab === 'log' ? ' active' : ''}`}
                onClick={() => { setSidebarTab('log'); setUnseen(null); }}
              >
                <ScrollText size={13} /> Log ({log.length})
                {unseen && <span className={`cell-sidebar-tab-dot ${unseen}`} title={unseen === 'error' ? 'Something failed' : 'Something needs attention'} />}
              </button>
              <button
                className={`cell-sidebar-tab${drawer.open ? ' active' : ''}`}
                onClick={drawer.toggle}
              >
                <Package size={13} /> Objects
              </button>
            </div>

            {sidebarTab === 'info' ? (
              <div className="cell-sidebar-pane">
                <CellPatchPicker patch={patchPlugin} error={patchError} onChoose={() => void choosePatch()} />
                <div className="cell-mode-tabs">
                  <button
                    className={`cell-mode-tab${pickMode === 'cell' ? ' active' : ''}`}
                    onClick={() => { setPickMode('cell'); setLS('pickMode', 'cell'); }}
                  >By name</button>
                  <button
                    className={`cell-mode-tab${pickMode === 'grid' ? ' active' : ''}`}
                    onClick={() => { setPickMode('grid'); setLS('pickMode', 'grid'); }}
                    title="Exterior cells are addressed by worldspace + grid coordinate"
                  >Exterior grid</button>
                </div>

                {pickMode === 'grid' && (
                  <>
                    <div className="cell-dropdown">
                      <div className="cell-dropdown-search">
                        <Search size={13} className="cell-search-icon" />
                        <input
                          value={worldspace}
                          onChange={e => setWorldspace(e.target.value)}
                          placeholder={noEnv ? 'Load a modlist first…' : 'Search worldspaces…'}
                          disabled={unavailable || noEnv}
                          onKeyDown={e => { if (e.key === 'Enter') loadGrid(); }}
                        />
                        {!noEnv && !!cell && pickMode === 'grid' && wsLoading && <span className="cell-dropdown-spinner" title="Updating…" />}
                      </div>
                      <div className="cell-dropdown-list cell-dropdown-list-short">
                        {noEnv || unavailable ? (
                          <div className="cell-suggest-empty">{unavailable ? 'Cell bridge unavailable.' : 'Load a modlist to browse worldspaces.'}</div>
                        ) : wsMatches === null ? (
                          <div className="cell-suggest-empty">Loading…</div>
                        ) : wsMatches.length === 0 ? (
                          <div className="cell-suggest-empty">No matching worldspaces.</div>
                        ) : (
                          wsMatches.map((h, i) => (
                            <div
                              key={`${h.FormKey}:${i}`}
                              className={`cell-suggest-row${worldspace.trim() === h.FormKey ? ' selected' : ''}`}
                              onClick={() => setWorldspace(h.FormKey)}
                            >
                              <span className="cell-suggest-id">{h.EditorID || h.FormKey}</span>
                              {h.Name && <span className="cell-suggest-name">"{h.Name}"</span>}
                              <span className="cell-suggest-plugin">{h.Plugin}</span>
                            </div>
                          ))
                        )}
                      </div>
                    </div>
                    <div className="cell-grid-inputs">
                      <label>X<input
                        type="number"
                        value={gridX}
                        onChange={e => setGridX(e.target.value)}
                        disabled={unavailable || noEnv}
                        onKeyDown={e => { if (e.key === 'Enter') loadGrid(); }}
                      /></label>
                      <label>Y<input
                        type="number"
                        value={gridY}
                        onChange={e => setGridY(e.target.value)}
                        disabled={unavailable || noEnv}
                        onKeyDown={e => { if (e.key === 'Enter') loadGrid(); }}
                      /></label>
                    </div>
                    <button
                      className="papyrus-run cell-load-btn"
                      onClick={() => loadGrid()}
                      disabled={busy || unavailable || noEnv || !worldspace.trim()
                        || parseCellGridCoordinate(gridX) === null || parseCellGridCoordinate(gridY) === null}
                    >
                      <Play size={14} /> {busy ? 'Loading…' : 'Load Cell'}
                    </button>
                    <button
                      className="papyrus-run cell-load-btn"
                      onClick={() => void createExteriorCell()}
                      disabled={busy || unavailable || noEnv || !worldspace.trim()
                        || parseCellGridCoordinate(gridX) === null || parseCellGridCoordinate(gridY) === null}
                      title="Create a new exterior CELL via CreateRecord with worldspace FormKey, x, and y"
                    >
                      <Play size={14} /> {busy ? 'Working…' : 'Create exterior CELL'}
                    </button>
                  </>
                )}

                {pickMode === 'cell' && (
                <div className="cell-dropdown">
                  <div className="cell-dropdown-search">
                    <Search size={13} className="cell-search-icon" />
                    <input
                      value={cellId}
                      onChange={e => setCellId(e.target.value)}
                      placeholder={noEnv ? 'Load a modlist first…' : 'Search cells by name, EditorID, or FormKey…'}
                      disabled={unavailable || noEnv}
                      onKeyDown={e => { if (e.key === 'Enter') load(); }}
                    />
                    {!noEnv && !!cell && matchesLoading && <span className="cell-dropdown-spinner" title="Updating…" />}
                  </div>
                  <div className="cell-dropdown-list">
                    {noEnv || unavailable ? (
                      <div className="cell-suggest-empty">{unavailable ? 'Cell bridge unavailable.' : 'Load a modlist to browse cells.'}</div>
                    ) : matches === null ? (
                      <div className="cell-suggest-empty">Loading…</div>
                    ) : matches.length === 0 ? (
                      <div className="cell-suggest-empty">No matching cells.</div>
                    ) : (
                      matches.map((h, i) => (
                        <div key={`${h.FormKey}:${i}`} className="cell-suggest-row" onClick={() => pickMatch(h)}>
                          <span className="cell-suggest-id">{h.EditorID || h.FormKey}</span>
                          {h.Name && <span className="cell-suggest-name">"{h.Name}"</span>}
                          <span className="cell-suggest-plugin">{h.Plugin}</span>
                        </div>
                      ))
                    )}
                  </div>
                </div>
                )}
                {pickMode === 'cell' && (
                <button className="papyrus-run cell-load-btn" onClick={() => load()} disabled={busy || unavailable || noEnv || !cellId.trim()}>
                  <Play size={14} /> {busy ? 'Loading…' : 'Load Cell'}
                </button>
                )}

                {result && (
                  <div className="cell-stats">
                    <div className="cell-stat"><span>Cell</span><strong>{result.cellEditorId || result.cellFormKey}</strong></div>
                    {loadedWorldspace && <div className="cell-stat"><span>Worldspace</span><strong>{loadedWorldspace}</strong></div>}
                    <div className="cell-stat"><span>Interior</span><strong>{result.interior ? 'Yes' : 'No'}</strong></div>
                    <div className="cell-stat"><span>References</span><strong>{result.referenceCount ?? references.length}</strong></div>
                    <div className="cell-stat"><span>With model</span><strong>{result.withModelCount ?? 0}</strong></div>
                    {failedModelCount > 0 && (
                      <div className="cell-stat cell-stat-warn"><span>Meshes unavailable</span><strong>{failedModelCount}</strong></div>
                    )}
                  </div>
                )}

                {result && <CellDetailTabs active={detailTab} onSelect={selectDetailTab} />}
                {detailTab === 'cell' && cellProps && (
                  <CellPropertiesPanel properties={cellProps} onEdit={editCellProperties} />
                )}
                {result && detailTab === 'terrain' && (
                  <>
                    {land.element
                      ?? <div className="cell-suggest-empty">{land.loadError ?? (land.loaded ? 'This cell has no terrain.' : 'Loading terrain…')}</div>}
                    {land.element && land.loadError && <div className="papyrus-warn">{land.loadError}</div>}
                  </>
                )}
                {result && detailTab === 'world' && (world.element
                  ?? <div className="cell-suggest-empty">{world.settled ? 'This cell is not in a worldspace.' : 'Loading worldspace…'}</div>)}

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
                      <button className="papyrus-copy" onClick={undoVisibility} disabled={history.undo.length === 0} title="Undo last hide/show">
                        Undo
                      </button>
                      <button className="papyrus-copy" onClick={redoVisibility} disabled={history.redo.length === 0} title="Redo last hide/show">
                        Redo
                      </button>
                      {hiddenRefs.size > 0 && <button className="papyrus-copy" onClick={unhideAll}>Unhide all <kbd>Alt+1</kbd></button>}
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
                  <div><kbd>Click</kbd> select · <kbd>1</kbd> hide · <kbd>Alt+1</kbd> unhide all</div>
                  <div><kbd>Shift+F</kbd> focus · <kbd>T</kbd> top-down · <kbd>M</kbd> markers · <kbd>D</kbd> deselect</div>
                  <div><kbd>Ctrl+Z</kbd> undo edit · <kbd>Ctrl+Y</kbd> redo edit · <kbd>Del</kbd> delete · <kbd>Ctrl+D</kbd> duplicate</div>
                  <div><kbd>G</kbd> move gizmo · <kbd>R</kbd> rotate gizmo (drag a selected reference)</div>
                </div>
                <div className="nif-view-hint">Drag to orbit · scroll to zoom · right-drag to pan</div>
                </>)}
              </div>
            ) : null}
            {sidebarTab === 'layers' && (
              <div className="cell-sidebar-pane">
                <CellLayersPanel typeGroups={typeGroups} hiddenTypes={hiddenTypes} onToggleType={toggleType} onShowAllTypes={showAllTypes} settings={lightSettings} onSettingsChange={setLightSettings} />
              </div>
            )}
            {sidebarTab === 'log' && <CellLogPane log={log} onClear={() => setLog([])} />}
            {selected && <SelectedSummary reference={selected} open={inspector.open} onShow={() => inspector.show('reference')} />}
          </div>

          <CellSidebarResizer width={sidebarWidth} viewportWidth={viewportWidth} onResize={setSidebarPref} onCommit={saveSidebarWidth} />

          <div className="papyrus-output nif-view-output">
            <CellProgressBanner progress={geoProgress} status={status} busy={busy} />
            {result
              ? <CellViewportStage
                  popped={popped}
                  onDockBack={dockBack}
                  references={references}
                  geometry={geometry}
                  lighting={result.lighting}
                  lightSettings={lightSettings}
                  loadTexture={loadCellTexture}
                  hiddenTypes={hiddenTypes}
                  hiddenRefs={hiddenRefs}
                  selectedKey={selected?.formKey ?? null}
                  onSelect={pickReference}
                  onHideSelected={hideSelected}
                  onUnhideAll={unhideAll}
                  onToggleMarkers={toggleMarkers}
                  onDeleteSelected={() => void deleteSelected()}
                  onDuplicateSelected={() => void duplicateSelected()}
                  onMoveEnd={moveEnd}
                  onReferenceDoubleClick={openReferenceDetails}
                  onTextureStats={onTextureStats}
                  placementApiRef={placementApiRef}
                  onPlaceDrop={placeFromDrop}
                  onDropLog={appendLog}
                  previewItem={previewItem}
                />
              : (
                <div className="nif-view-empty">
                  {unavailable ? 'Cell bridge unavailable.'
                    : noEnv ? 'Load a modlist first, then pick a cell from the list.'
                    : pickMode === 'grid' ? 'Pick a worldspace, enter its grid X/Y, and press Load Cell.'
                    : 'Pick a cell from the list, or paste a FormKey/EditorID and press Load Cell.'}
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
    </div>
  );
}
