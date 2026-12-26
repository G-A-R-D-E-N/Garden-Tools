import type { CellHost, CellListItem, CellPlacedReference, CellReferencesResult } from '../../core/backend';
import { parseCellGridCoordinate, streamCellGeometry } from './cellPanelData';
import { setLS } from './cellStorage';
import type { CellSceneState } from './useCellSceneState';
import type { CellSelection } from './useCellSelection';
import type { CellSections } from './useCellSections';
import type { CellPicker } from './useCellPicker';
import type { CellLog } from './useCellPanelShell';

export interface CellLoadArgs {
  scene: CellSceneState;
  selection: CellSelection;
  sections: CellSections;
  picker: CellPicker;
  ui: CellLog;
}

type RunLoad = (fetchReferences: () => Promise<string>, focusKey?: string) => Promise<void>;

function useRunCellLoad({ scene, selection, sections, ui }: CellLoadArgs): RunLoad {
  const { cell, geometryCacheRef, loadSeqRef, pollTimerRef, setGeometry, setGeoProgress } = scene;
  const { land, world } = sections;
  const { setBusy, setStatus, appendLog } = ui;

  return async (fetchReferences, focusKey) => {
    if (!cell) return;
    const mine = ++loadSeqRef.current;
    scene.setDisplayedVersion(mine);
    const live = () => mine === loadSeqRef.current;
    setBusy(true);
    scene.clearScene();
    land.reset();
    world.reset();
    selection.setSelected(null);
    selection.visibility.reset();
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
      scene.setResult(parsed);
      if (parsed.cellFormKey) {
        void world.loadFor(parsed.cellFormKey, live);
        void land.loadFor(parsed.cellFormKey, live);
        void scene.loadCellProperties(parsed.cellFormKey, live);
      }
      const refs = parsed.references ?? [];
      const focused = focusKey ? refs.find(ref => ref.formKey === focusKey) : undefined;
      if (focused) { selection.pickReference(focused); selection.openReferenceDetails(focused); }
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
}

export async function resolveWorldspaceFormKey(cell: CellHost | undefined, ws: string): Promise<string | null> {
  if (!cell || !ws) return null;
  try {
    const reply = JSON.parse(await cell.ResolveWorldspaceId(ws)) as { worldspaceFormKey?: string | null };
    return reply.worldspaceFormKey ?? null;
  } catch {
    return null;
  }
}

export function useCellLoader(args: CellLoadArgs) {
  const { scene, picker } = args;
  const { cell, loadedWorldspace } = scene;
  const { cellId, worldspace, setWorldspace, gridX, gridY, setGridX, setGridY } = picker;
  const runLoad = useRunCellLoad(args);

  const load = async (idOverride?: string) => {
    const id = (idOverride ?? cellId).trim();
    if (!cell || !id) return;
    setLS('cellId', id);
    await runLoad(() => cell.GetPlacedReferences(id));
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
  const pickItem = (item: CellListItem) => {
    void load(item.formKey);
  };

  return { load, loadGrid, openNeighbourReference, pickItem };
}

export type CellLoader = ReturnType<typeof useCellLoader>;
