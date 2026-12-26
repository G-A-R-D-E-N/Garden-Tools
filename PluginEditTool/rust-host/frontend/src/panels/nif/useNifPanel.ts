import { useState, type DragEvent } from 'react';
import { getMaterial, getNif } from '../../core/backend';
import { useDialogs } from '../../core/useDialogs';
import type { OpenedDataFile } from '../../dataFiles/dataFilesClient';
import { useDataCopies } from '../../dataFiles/useDataFileQuery';
import type { NifMode } from './NifPanelOutput';
import { nifBrowse } from './nifBrowse';
import { handleNifDrop } from './nifDrop';
import { baseName } from './nifPanelText';
import { useConnectMarkers } from './useConnectMarkers';
import { useNifForm } from './useNifForm';
import { useNifGeometry } from './useNifGeometry';
import { useNifMaterial } from './useNifMaterial';
import { useNifOpen, type NifOpenRequest } from './useNifOpen';
import { useNifRun } from './useNifRun';
import { useNifTree } from './useNifTree';

export interface NifPanelProps {
  onClose: () => void;
  openRequest?: NifOpenRequest | null;
  onOpenRequestHandled?: () => void;
}

export type NifPanelModel = ReturnType<typeof useNifPanel>;

export function useNifPanel({ onClose, openRequest = null, onOpenRequestHandled }: NifPanelProps) {
  const form = useNifForm();
  const { mode, setMode, nifPath, setNifPath, setMatPath, texRoot, matPath } = form;
  const [busy, setBusy] = useState(false);
  const [dragOver, setDragOver] = useState(false);
  const [paintBusy, setPaintBusy] = useState(false);
  const [uvSaving, setUvSaving] = useState(false);
  const [stagedPaths, setStagedPaths] = useState<ReadonlySet<string>>(() => new Set());
  const [editorDirty, setEditorDirty] = useState(false);
  const [connectDirty, setConnectDirty] = useState(false);
  const [segmentsDirty, setSegmentsDirty] = useState(false);
  const [weightsDirty, setWeightsDirty] = useState(false);
  const [log, setLog] = useState<string[]>([]);
  const nif = getNif();
  const { confirm: askConfirm } = useDialogs();
  const confirmDiscard = async (dirty: boolean, message: string) => !dirty || askConfirm({
    title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard', message,
  });
  const appendLog = (line: string) =>
    setLog(prev => [`[${new Date().toLocaleTimeString()}] ${line}`, ...prev].slice(0, 200));

  const geometry = useNifGeometry({ nifPath, texRoot, setBusy, appendLog });
  const { geo, geoPath, setGeoInfo, loadGeo } = geometry;
  const trees = useNifTree({
    nif, nifPath, editorDirty, connectDirty, segmentsDirty, confirmDiscard, setBusy, setGeoInfo, appendLog, loadGeo,
  });
  const { treePath, loadTree, abandonTreeLoad } = trees;
  const connect = useConnectMarkers(nif, treePath, geo, mode);
  const material = useNifMaterial({ matPath, confirmDiscard, setBusy, appendLog });
  const { matDirty, loadMaterial } = material;
  const dataFiles = useDataCopies(appendLog);

  const loadUv = async (path?: string) => {
    const p = (path ?? nifPath).trim();
    if (!await confirmDiscard(editorDirty, `Loading ${baseName(p)} replaces the open file and discards its unsaved UV edits.`)) return;
    await loadGeo(p);
  };

  const anyDirty = editorDirty || matDirty || connectDirty || segmentsDirty || weightsDirty;
  const changeMode = async (next: NifMode) => {
    if (next === mode) return true;
    if (!await confirmDiscard(anyDirty, 'Switching modes discards the unsaved edits in the open file.')) return false;
    if (mode === 'edit') abandonTreeLoad();
    setMode(next);
    // Other modes write NIFs in place, so the kept tree's source hash may be stale.
    if (next === 'edit' && treePath) void loadTree(treePath, true);
    return true;
  };
  const requestClose = async () => {
    if (!await confirmDiscard(anyDirty, 'Closing the NIF panel discards the unsaved edits in the open file.')) return;
    onClose();
  };

  const runner = useNifRun({
    nif, form, askConfirm, appendLog, setBusy,
    loaders: { materials: () => loadMaterial(), view: () => loadGeo(), uv: () => loadUv(), edit: () => loadTree() },
  });

  const stage = (path: string) => setStagedPaths(prev => new Set(prev).add(path));
  const onDrop = (e: DragEvent) => handleNifDrop(e, {
    nif, form, appendLog, setDragOver, stage, changeMode, loadGeo, loadUv, loadTree, loadMaterial,
  });

  const openPath = (path: string) => {
    if (mode === 'view') void loadGeo(path);
    else if (mode === 'uv') void loadUv(path);
    else if (mode === 'edit') void loadTree(path);
  };
  useNifOpen({ openRequest, onOpenRequestHandled, setNifPath, openPath });

  const openDataNif = (file: OpenedDataFile) => { dataFiles.remember(file); setNifPath(file.diskPath); openPath(file.diskPath); };
  const openDataMaterial = (file: OpenedDataFile) => { dataFiles.remember(file); setMatPath(file.diskPath); void loadMaterial(file.diskPath); };
  const reportDataError = (message: string) => appendLog('✗ ' + message);

  const matHost = getMaterial();
  return {
    ...form, ...geometry, ...trees, ...connect, ...material, ...runner, ...nifBrowse(nif, form, appendLog),
    nif, unavailable: !nif, matHost, matUnavailable: !matHost, busy, dragOver, setDragOver, paintBusy, setPaintBusy, uvSaving, setUvSaving,
    stagedPaths, editorDirty, setEditorDirty, setConnectDirty, setSegmentsDirty, setWeightsDirty, log, setLog, appendLog, dataFiles,
    changeMode, requestClose, onDrop, openDataNif, openDataMaterial, reportDataError, onGeoSaved: () => loadGeo(geoPath),
  };
}
