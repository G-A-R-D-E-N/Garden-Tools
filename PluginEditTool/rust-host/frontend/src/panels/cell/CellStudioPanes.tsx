import {
  CellBrowserSidebar, CellPanelStage, CellStudioHeader, CellToolsDock, ReferenceInspectorDock,
} from './CellPanelViews';
import { saveSidebarWidth } from './cellPanelData';
import type { CellStudio } from './useCellStudio';

type PaneProps = { studio: CellStudio };

export function CellHeaderPane({ studio, onClose }: PaneProps & { onClose: () => void }) {
  const { scene, selection, patch, layout, popout, ui, drawer } = studio;
  const { navmesh } = studio.sections;
  return (
    <CellStudioHeader
      result={scene.result} worldspace={scene.loadedWorldspace} referenceCount={selection.references.length}
      patch={patch.patchPlugin} patchError={patch.patchError} patchWarning={patch.previsWarningText}
      onChoosePatch={() => void patch.choosePatch()}
      browser={{ open: layout.browserOpen, toggle: layout.toggleBrowser }} tools={{ open: layout.toolsOpen, toggle: layout.toggleTools }}
      drawer={drawer} navmesh={{ open: navmesh.active, toggle: () => navmesh.controller.setActive(a => !a) }}
      popped={popout.popped} onPopOut={popout.popOut} onDockBack={popout.dockBack} onError={ui.setStatus} onClose={onClose}
    />
  );
}

export function CellBrowserColumn({ studio }: PaneProps) {
  const { layout, picker, loader, scene, creation, ui } = studio;
  return (
    <CellBrowserSidebar
      sidebarWidth={layout.sidebarWidth} viewportWidth={layout.viewportWidth}
      onResize={layout.setSidebarPref} onCommitWidth={saveSidebarWidth}
      pickMode={picker.pickMode} onPickMode={picker.choosePickMode}
      cellId={picker.cellId} onCellId={picker.setCellId} activeCellFormKey={scene.result?.cellFormKey ?? null}
      catalog={picker.catalog} kindFilter={picker.kindFilter} onKindFilter={picker.setKindFilter}
      worldspaceFilter={picker.worldspaceFilter} onWorldspaceFilter={picker.setWorldspaceFilter}
      pluginFilter={picker.pluginFilter} onPluginFilter={picker.setPluginFilter}
      sortBy={picker.sortBy} onSortBy={picker.setSortBy} worldspace={picker.worldspace} onWorldspace={picker.setWorldspace}
      wsMatches={picker.wsMatches} wsLoading={picker.wsLoading}
      gridX={picker.gridX} gridY={picker.gridY} onGridX={picker.setGridX} onGridY={picker.setGridY}
      busy={ui.busy} unavailable={!scene.cell} noEnv={picker.noEnv}
      onLoad={() => void loader.load()} onLoadGrid={() => void loader.loadGrid()}
      onCreate={() => void creation.createExteriorCell()} onPickItem={loader.pickItem}
      onCellMenu={(item, x, y) => picker.setCellMenu({ item, x, y })} refreshToken={picker.catalogToken}
    />
  );
}

export function CellStagePane({ studio }: PaneProps) {
  const { ui, scene, selection, popout, propertyEdits, batch, placement, loader, patch, picker } = studio;
  const { navmesh } = studio.sections;
  return (
    <CellPanelStage
      geoProgress={scene.geoProgress} status={ui.status} busy={ui.busy}
      navmeshPanel={navmesh.panel} navmeshActive={navmesh.active} setNavmeshShown={navmesh.setShown}
      result={scene.result} popped={popout.popped} popOut={popout.popOut} dockBack={popout.dockBack} references={selection.references} geometry={scene.geometry}
      skyData={scene.skyData} lightSettings={studio.lightSettings} hiddenTypes={selection.visibility.hiddenTypes}
      viewHiddenRefs={selection.viewHiddenRefs} selected={selection.selected} pickReference={selection.pickReference}
      hideSelected={selection.hideSelected} unhideAll={selection.visibility.unhideAll}
      toggleMarkers={selection.toggleMarkers} deleteSelected={batch.deleteSelected} duplicateSelected={batch.duplicateSelected}
      moveEnd={propertyEdits.moveEnd} selectionSet={selection.selectionSet} selectMany={selection.selectMany}
      commitTransforms={propertyEdits.commitTransforms} cellProps={scene.cellProps} loadCollision={scene.loadCollision}
      loadedWorldspace={scene.loadedWorldspace} cell={scene.cell} neighbourSource={scene.neighbourSource}
      openReferenceDetails={selection.openReferenceDetails} openNeighbourReference={loader.openNeighbourReference}
      onTextureStats={scene.onTextureStats} placementApiRef={scene.placementApiRef} placeFromDrop={placement.placeFromDrop}
      appendLog={ui.appendLog} previewItem={studio.previewItem} attachScene={studio.attachScene}
      unavailable={!scene.cell} noEnv={picker.noEnv} pickMode={picker.pickMode} drawer={studio.drawer}
      patchPlugin={patch.patchPlugin} placeAt={placement.placeAt} setPreviewItem={studio.setPreviewItem}
    />
  );
}

export function CellToolsColumn({ studio }: PaneProps) {
  const { ui, scene, selection, patch, propertyEdits } = studio;
  const { land, landscape, world, detailTab, selectDetailTab, editSelected } = studio.sections;
  const { visibility, inspector } = selection;
  const failedModelCount = Object.values(scene.geometry).filter(g => 'error' in g).length;
  return (
    <CellToolsDock
      sidebarTab={ui.sidebarTab} setSidebarTab={ui.setSidebarTab} log={ui.log} onClearLog={ui.clearLog}
      unseen={ui.unseen} clearUnseen={ui.clearUnseen} result={scene.result} loadedWorldspace={scene.loadedWorldspace}
      references={selection.references} failedModelCount={failedModelCount} detailTab={detailTab} selectDetailTab={selectDetailTab}
      cellProps={scene.cellProps} editCellProperties={propertyEdits.editCellProperties} moveCellGrid={propertyEdits.moveCellGrid}
      landElement={land.element} landLoadError={land.loadError} landLoaded={land.loaded} landscapeElement={landscape.element}
      worldElement={world.element} worldSettled={world.settled} cell={scene.cell} patchPlugin={patch.patchPlugin}
      selected={selection.selected} editSelected={editSelected} appendLog={ui.appendLog} placementApiRef={scene.placementApiRef}
      texStats={scene.texStats} hiddenRefsSize={visibility.hiddenRefs.size}
      canUndoVis={visibility.history.undo.length > 0} canRedoVis={visibility.history.redo.length > 0}
      onUndoVis={visibility.undo} onRedoVis={visibility.redo} onUnhideAll={visibility.unhideAll}
      typeGroups={selection.typeGroups} hiddenTypes={visibility.hiddenTypes} onToggleType={visibility.toggleType}
      onShowAllTypes={visibility.showAllTypes} lightSettings={studio.lightSettings}
      onLightSettingsChange={studio.setLightSettings} skyData={scene.skyData} layers={selection.layers}
      onCreateLayer={propertyEdits.createLayer} onAssignLayer={propertyEdits.assignLayer} onPickReference={selection.pickReference}
      inspectorOpen={inspector.open} onShowInspector={() => inspector.show('reference')} relationsElement={studio.relations.element}
    />
  );
}

export function CellInspectorColumn({ studio }: PaneProps) {
  const { selection, layout, patch, batch, referenceEdits } = studio;
  const { editCounts } = patch;
  return (
    <ReferenceInspectorDock
      selected={selection.selected}
      inspector={selection.inspector}
      refRevision={selection.refRevision}
      viewportWidth={layout.viewportWidth}
      onHide={() => selection.hideSelected()}
      onDeselect={() => selection.setSelected(null)}
      edit={{ patchChosen: patch.patchPlugin !== '', onChoosePatch: () => void patch.choosePatch(),
        canUndo: editCounts.undo > 0,
        canRedo: editCounts.redo > 0,
        onEdit: referenceEdits.editReference,
        onDelete: () => void batch.deleteSelected(),
        onDuplicate: () => void batch.duplicateSelected(),
        onUndoEdit: () => void referenceEdits.stepEdit(true),
        onRedoEdit: () => void referenceEdits.stepEdit(false),
      }}
    />
  );
}
