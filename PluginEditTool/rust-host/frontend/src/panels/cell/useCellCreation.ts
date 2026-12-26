import { getBackend } from '../../core/backend';
import { useCellListActions, type useDialogs } from './cellPanelHooks';
import { createExteriorCellOp } from './cellPanelActions';
import { LS, setLS } from './cellStorage';
import { resolveWorldspaceFormKey, type CellLoader } from './useCellLoader';
import type { CellSceneState } from './useCellSceneState';
import type { CellPatch } from './useCellPatch';
import type { CellPicker } from './useCellPicker';
import type { CellLog } from './useCellPanelShell';

export interface CellCreationArgs {
  scene: CellSceneState;
  patch: CellPatch;
  picker: CellPicker;
  loader: CellLoader;
  ui: CellLog;
  dialogs: ReturnType<typeof useDialogs>;
}

export function useCellCreation({ scene, patch, picker, loader, ui, dialogs }: CellCreationArgs) {
  const { cell, activeCellKeyRef } = scene;
  const { patchPlugin, adoptTarget } = patch;
  const { setBusy, setStatus, appendLog } = ui;
  const { pickPlugin, prompt, confirm } = dialogs;

  const createExteriorCell = async () => {
    const backend = getBackend();
    if (!backend || !cell) return;
    await createExteriorCellOp({
      backend, cell, worldspace: picker.worldspace, gridX: picker.gridX, gridY: picker.gridY,
      resolveWorldspaceFormKey: ws => resolveWorldspaceFormKey(cell, ws), askForTarget: pickPlugin,
      defaultTarget: LS('gizmoPatch', 'CellEdits.esp'), setBusy, setStatus, appendLog,
      onCreated: async (target, formKey) => {
        adoptTarget(target);
        await loader.loadGrid(formKey);
      },
    });
  };

  const adoptCellTarget = (target: string) => {
    adoptTarget(target);
    picker.refreshCatalog();
  };
  const cellListActions = useCellListActions({
    backend: getBackend(),
    cell,
    dialogs: { prompt, pickPlugin, confirm },
    defaultTarget: patchPlugin || LS('gizmoPatch', 'CellEdits.esp'),
    report: (line, logLine) => { setStatus(line); appendLog(logLine); },
    onChanged: async (formKey, target) => { adoptCellTarget(target); await loader.load(formKey); },
    onDeleted: formKey => {
      picker.refreshCatalog();
      const typed = picker.cellId.trim() === formKey;
      if (!typed && activeCellKeyRef.current !== formKey) return;
      if (typed) { picker.setCellId(''); setLS('cellId', ''); }
      scene.setResult(null);
    },
    onWorldspaceCreated: (_worldspace, editorId, target) => {
      adoptCellTarget(target);
      picker.choosePickMode('grid');
      picker.setWorldspace(editorId); setLS('worldspace', editorId);
      picker.setGridX('0'); picker.setGridY('0');
    },
  });

  return { createExteriorCell, cellListActions };
}
