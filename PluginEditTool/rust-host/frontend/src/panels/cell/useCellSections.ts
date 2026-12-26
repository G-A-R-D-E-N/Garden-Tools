import {
  getBackend, getCell,
  type CellHost, type CellReferencesResult,
} from '../../core/backend';
import { errorText, saveFailureText } from '../../core/errors';
import { envRefreshWarning } from './patch/cellPatchTarget';
import { restoreMove } from './patch/useCellTransformCommit';
import { fetchMissingGeometry } from './cellPanelData';
import {
  useCellLandSection, useDetailTab, useLandscapeEditor, useNavmeshEditor, useWorldPropertiesSection, type useDialogs,
} from './cellPanelHooks';
import type { CellSceneState } from './useCellSceneState';
import type { CellSelection } from './useCellSelection';
import type { CellPatch } from './useCellPatch';
import type { CellLog } from './useCellPanelShell';

interface ReloadContext {
  scene: CellSceneState;
  setSelected: CellSelection['setSelected'];
  appendLog: (line: string) => void;
  refreshSections: (cellKey: string, live: () => boolean) => Promise<unknown>;
}

async function reloadCellReferences(context: ReloadContext, select: string | null, from: string | null, reloadRefs: boolean) {
  const { scene, setSelected, appendLog, refreshSections } = context;
  const { loadSeqRef, geometry } = scene;
  const c = getCell();
  const cellKey = scene.result?.cellFormKey;
  if (!c || !cellKey) return;
  const mine = loadSeqRef.current;
  const live = () => mine === loadSeqRef.current;
  if (!reloadRefs) {
    await refreshSections(cellKey, live);
    return;
  }
  const parsed = JSON.parse(await c.GetPlacedReferences(cellKey)) as CellReferencesResult;
  if (!live()) return;
  if (parsed.error) { appendLog('✗ ' + parsed.error); return; }
  scene.setResult(parsed);
  setSelected(prev => {
    const follow = prev?.formKey === from || (from === null && select !== null);
    const key = follow ? select : (prev?.formKey ?? null);
    return parsed.references?.find(r => r.formKey === key) ?? null;
  });
  const fetched = await fetchMissingGeometry(c, parsed.references ?? [], geometry, live, appendLog);
  if (fetched) scene.setGeometry(prev => ({ ...prev, ...fetched }));
  await refreshSections(cellKey, live);
}

export type MoveStamp = () => string | undefined;

export type CellMutate = (label: string, patch: string, from: string | null,
  act: (c: CellHost, sessionId: number | null) => Promise<string | null>, reloadRefs?: boolean,
  moveStamp?: MoveStamp) => Promise<string | null>;

export type EditSelectedCell = (label: string, from: string | null,
  act: (c: CellHost, patch: string, sessionId?: number | null) => Promise<string | null>,
  moveStamp?: MoveStamp) => Promise<boolean>;

interface MutationContext {
  scene: CellSceneState;
  patch: CellPatch;
  appendLog: (line: string) => void;
  setRefRevision: CellSelection['setRefRevision'];
  reload: (select: string | null, from: string | null, reloadRefs: boolean, keepLand?: boolean) => Promise<void>;
}

// Constraint: a move whose save fails is undone here, or the next save of the patch would write it.
async function saveOrUndoMove(save: () => Promise<string>, undo: (() => Promise<void>) | null): Promise<string> {
  try {
    const reply = await save();
    if (undo && saveFailureText(reply)) throw new Error(reply);
    return reply;
  } catch (e) {
    await undo?.();
    throw e;
  }
}

async function runCellMutation(context: MutationContext, ...[label, patchName, from, act, reloadRefs = true, moveStamp]: Parameters<CellMutate>) {
  const { scene, patch, appendLog, setRefRevision, reload } = context;
  const { loadSeqRef, activeCellKeyRef } = scene;
  const { patchSessionsRef } = patch;
  const c = getCell();
  const backend = getBackend();
  if (!c || !backend) return 'Cell bridge not available.';
  const cellKey = scene.result?.cellFormKey;
  const version = loadSeqRef.current;
  const reloadIfShown = async (select: string | null, start: string | null, refs: boolean, keepLand = true) => {
    try {
      if (cellKey === activeCellKeyRef.current && version === loadSeqRef.current)
        await reload(select, start, refs, keepLand);
    } catch (e) {
      appendLog('✗ reload failed: ' + errorText(e));
    }
  };
  try {
    const session = await patch.ensureSession(patchName);
    if (session.error) return session.error;
    const select = await act(c, session.sessionId);
    const stamp = moveStamp?.();
    const saveMsg = await saveOrUndoMove(() => backend.SavePlugin(patchName, ''),
      stamp ? () => restoreMove({ appendLog }, c, patchName, stamp, session.sessionId) : null);
    appendLog(`• ${label} -> ${patchName}`);
    if (saveFailureText(saveMsg)) appendLog('✗ save: ' + saveMsg);
    const warning = envRefreshWarning(saveMsg);
    if (warning) appendLog('✗ data reload after save: ' + warning);
    await reloadIfShown(select, from, reloadRefs);
    return null;
  } catch (e) {
    const message = errorText(e);
    if (/SessionChanged/i.test(message)) patchSessionsRef.current.delete(patchName.toLowerCase());
    appendLog(`✗ ${label} failed: ` + message);
    if (/CellLandStale/.test(message)) await reloadIfShown(null, null, false, false);
    return message;
  } finally {
    setRefRevision(r => r + 1);
    await patch.refreshEditCounts(patchName).catch(e => appendLog('✗ edit counts: ' + errorText(e)));
  }
}

export interface CellSectionsArgs {
  scene: CellSceneState;
  selection: CellSelection;
  patch: CellPatch;
  ui: CellLog;
  confirm: ReturnType<typeof useDialogs>['confirm'];
}

export function useCellSections({ scene, selection, patch, ui, confirm }: CellSectionsArgs) {
  const { cell, result, cellProps, loadSeqRef } = scene;
  const { appendLog, busy } = ui;
  const { patchPlugin, ensurePatch, exclusive } = patch;
  const { setSelected, setRefRevision } = selection;

  const reloadReferences = (select: string | null, from: string | null, reloadRefs = true, keepLand = true) => reloadCellReferences({
    scene, setSelected, appendLog,
    refreshSections: (cellKey, live) => Promise.all([scene.loadCellProperties(cellKey, live), land.reload(live, keepLand), world.reload(live)]),
  }, select, from, reloadRefs);

  const mutate: CellMutate = (...args) =>
    runCellMutation({ scene, patch, appendLog, setRefRevision, reload: reloadReferences }, ...args);

  const section = { cell, appendLog, ensurePatch, exclusive, mutate };
  const land = useCellLandSection(section);
  const navmesh = useNavmeshEditor({ ...section, cellKey: result?.cellFormKey, patchPlugin });
  const world = useWorldPropertiesSection({ ...section, onWorldspace: scene.setLoadedWorldspace, confirm });
  const [detailTab, selectDetailTab] = useDetailTab(
    result?.cellFormKey, result?.interior, busy, land.loaded, land.hasLand, loadSeqRef);
  const landscape = useLandscapeEditor({
    section, land: land.data, gridX: cellProps?.gridX, gridY: cellProps?.gridY, onActivate: () => selectDetailTab('terrain'),
  });

  const editSelected: EditSelectedCell = (label, from, act, moveStamp) => exclusive(async () => {
    const target = await ensurePatch();
    if (!target) { appendLog(`x ${label} not saved -- no patch plugin chosen.`); return false; }
    return (await mutate(label, target, from, (c, sessionId) => act(c, target, sessionId), true, moveStamp)) === null;
  }, label);

  return { reloadReferences, mutate, editSelected, land, navmesh, world, detailTab, selectDetailTab, landscape };
}

export type CellSections = ReturnType<typeof useCellSections>;
