import { useState } from 'react';
import {
  useCellExternalSync, useCellPopoutHost, useDialogs, useDrawerState, useLightingSettings, usePlaceObjects,
  usePrewarmBaseObjects, useReferenceRelations, useSceneAttach, type CellPopoutActions,
} from './cellPanelHooks';
import { makeDragPayload, type BaseObjectItem, type PlaceMode } from './cellPanelActions';
import type { CellSceneHost } from './cellPanelData';
import { useCellLog, useCellPanelLayout } from './useCellPanelShell';
import { useCellSceneState, type CellSceneState } from './useCellSceneState';
import { useCellSelection, type CellSelection } from './useCellSelection';
import { useCellPatch } from './useCellPatch';
import { useCellPicker } from './useCellPicker';
import { useCellSections, type CellSections } from './useCellSections';
import { useCellLoader, type CellLoader } from './useCellLoader';
import { useCellCreation } from './useCellCreation';
import { useCellPropertyEdits, useCellReferenceEdits, useCellSelectionEdits } from './useCellEdits';

interface ViewArgs {
  scene: CellSceneState;
  selection: CellSelection;
  sections: CellSections;
  loader: CellLoader;
  picker: { setCellId: (cellId: string) => void };
  appendLog: (line: string) => void;
}

function useCellRelationsAttach({ scene, selection, sections, loader, picker, appendLog }: ViewArgs) {
  const { result, cell } = scene;
  const { selectionKeys, refRevision, references, pickReference, pendingCopiesRef } = selection;
  const relations = useReferenceRelations({
    cell, selectedKey: selectionKeys.length === 1 ? selectionKeys[0] : null, revision: refRevision,
    interior: result?.interior === true, references, onSelect: key => pickReference(references.find(r => r.formKey === key) ?? null),
    log: appendLog, onLoadCell: (cellKey, key) => { pendingCopiesRef.current = [key]; picker.setCellId(cellKey); void loader.load(cellKey); },
  });
  const attachScene = useSceneAttach<CellSceneHost>(
    useSceneAttach<CellSceneHost>(sections.landscape.attach, sections.navmesh.onSceneReady), relations.attach);
  return { relations, attachScene };
}

function usePlaceAt(scene: CellSceneState, sections: CellSections, appendLog: (line: string) => void, isBusy: () => boolean) {
  const { result, placementApiRef, isDisplayedCellCurrent } = scene;
  const { place, placeFromDrop } = usePlaceObjects(result?.cellFormKey, sections.editSelected, appendLog, isBusy, isDisplayedCellCurrent);
  const placeAt = (items: BaseObjectItem[], mode: PlaceMode) => {
    const where = mode === 'origin' ? { x: 0, y: 0, z: 0 } : placementApiRef.current?.viewCentre();
    if (!where) { appendLog(result?.cellFormKey ? 'x place not saved -- the cell view is not ready yet.' : 'x place not saved -- load a cell first.'); return; }
    void place(makeDragPayload(items).items, where);
  };
  return { placeAt, placeFromDrop };
}

function useCellPopout(scene: CellSceneState, selection: CellSelection, actions: CellPopoutActions) {
  const { result, displayedVersion, isDisplayedCellCurrent } = scene;
  const { references, visibility, viewHiddenRefs, selected } = selection;
  return useCellPopoutHost({
    cellKey: result?.cellFormKey ?? null, loadVersion: displayedVersion, isCurrent: isDisplayedCellCurrent,
    references, lighting: result?.lighting ?? null, hiddenTypes: visibility.hiddenTypes, hiddenRefs: viewHiddenRefs,
    selectedKey: selected?.formKey ?? null,
  }, actions);
}

export function useCellStudio() {
  const dialogs = useDialogs();
  const ui = useCellLog();
  const { appendLog, setStatus } = ui;
  const [lightSettings, setLightSettings] = useLightingSettings();
  const drawer = useDrawerState();
  usePrewarmBaseObjects();
  const [previewItem, setPreviewItem] = useState<BaseObjectItem | null>(null);
  const layout = useCellPanelLayout();
  const scene = useCellSceneState(appendLog);
  const selection = useCellSelection(scene.result, scene.geometry, layout.viewportWidth);
  const patch = useCellPatch({
    cellKey: scene.result?.cellFormKey, refRevision: selection.refRevision, appendLog, askForTarget: dialogs.pickPlugin,
    onChosen: () => selection.setRefRevision(r => r + 1),
  });
  const picker = useCellPicker(scene.cell, setStatus);
  const sections = useCellSections({ scene, selection, patch, ui, confirm: dialogs.confirm });
  const loader = useCellLoader({ scene, selection, sections, picker, ui });
  const creation = useCellCreation({ scene, patch, picker, loader, ui, dialogs });
  const { relations, attachScene } = useCellRelationsAttach({ scene, selection, sections, loader, picker, appendLog });
  const placement = usePlaceAt(scene, sections, appendLog, () => patch.busyRef.current);
  useCellExternalSync({
    cellFormKey: scene.result?.cellFormKey, gizmoPatchRef: patch.gizmoPatchRef, busyRef: patch.busyRef, appendLog,
    reloadReferences: sections.reloadReferences, setRefRevision: selection.setRefRevision, refreshEditCounts: patch.refreshEditCounts,
  });
  const editArgs = { scene, selection, patch, sections, appendLog };
  const batch = useCellSelectionEdits(editArgs);
  const referenceEdits = useCellReferenceEdits(editArgs);
  const propertyEdits = useCellPropertyEdits({ ...editArgs, editReference: referenceEdits.editReference });
  const popout = useCellPopout(scene, selection, {
    select: selection.pickReference, hide: ref => selection.hideSelected(ref), unhideAll: selection.visibility.unhideAll,
    toggleMarkers: selection.toggleMarkers, remove: ref => void batch.deleteSelected(ref),
    duplicate: ref => void batch.duplicateSelected(ref), details: selection.openReferenceDetails, move: propertyEdits.moveEnd,
    drop: placement.placeFromDrop, log: appendLog,
  });

  return {
    ui, layout, scene, selection, patch, picker, sections, loader, creation, relations, attachScene, placement,
    batch, referenceEdits, propertyEdits, popout, lightSettings, setLightSettings, drawer, previewItem, setPreviewItem,
  };
}

export type CellStudio = ReturnType<typeof useCellStudio>;
