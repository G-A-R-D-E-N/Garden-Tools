import { useEffect } from 'react';
import { captureView, createCameraActions, frameScene, restoreView } from './cellViewportCamera';
import { createSelectionSync, type SelectionSync } from './cellViewportHighlights';
import {
  attachMarqueeSelection, attachViewportGizmo, attachViewportKeys, type GizmoMode,
} from './cellViewportInteraction';
import { attachPickListeners, attachPlacement, createPicker, refScreenPointsOf } from './cellViewportPointers';
import {
  applyCellVisibility, applyHidden, bindCellLightOrbit, createBillboardUpdater, disposeSceneObjects, setLightWire,
} from './cellViewportScene';
import { buildCellContent, createCellStage, type CellContent, type CellStage } from './cellViewportSetup';
import { createViewActions, createViewportTools } from './cellViewportTooling';
import type { CellViewportProps, CellWorld } from './cellViewportTypes';
import type { ViewportRefs } from './useCellViewportRefs';

type SceneSession = {
  stage: CellStage;
  content: CellContent;
  selection: SelectionSync;
  refs: ViewportRefs;
  props: CellViewportProps;
  world: CellWorld;
};

function attachCellInput(session: SceneSession, setGizmoMode: (mode: GizmoMode) => void) {
  const { stage, content, selection, refs, props, world } = session;
  const { mount, scene, camera, renderer, controls } = stage;
  const { worldCenter, refByKey, keyToInstances, lightRig } = content;
  const { selectionKeys, syncHighlights, commitTransforms } = selection;
  const { selectedKeyRef, gizmoModeRef, toolsRef, hiddenRefsRef, onSelectManyRef, paintRef } = refs;
  const gizmo = attachViewportGizmo({
    scene, camera, domElement: renderer.domElement, controls, worldCenter, refByKey, keyToInstances,
    selectedKeyRef, gizmoModeRef, toolsRef, selectionKeys, syncHighlights, commitTransforms,
  });
  const { transformControls } = gizmo;
  refs.gizmoAttachRef.current = gizmo.attachGizmoTo;

  const picker = createPicker(stage, content);
  const picking = attachPickListeners({ dom: renderer.domElement, picker, transformControls, refs, world, selectionKeys });
  let spaceHeld = false;
  const detachMarquee = attachMarqueeSelection({
    mount, controls, transformControls, isSpaceHeld: () => spaceHeld,
    onSelectManyRef, selectedKeyRef, selectionKeys,
    refScreenPoints: () => refScreenPointsOf(stage, content, hiddenRefsRef.current),
  });
  const placing = attachPlacement(stage, picker, transformControls, refs);

  const view = createCameraActions(stage, content);
  const { focusOn, topDownOn, setOrbitTarget, viewCentre } = view;
  refs.cameraApiRef.current = view;
  const { placementApiRef, selectedKey } = props;
  if (placementApiRef) {
    placementApiRef.current = {
      pointAt: picker.pointAt, viewCentre, cursorPoint: placing.cursorPoint, groundAt: picker.groundAt,
      setPaint: stroke => { paintRef.current = stroke; },
    };
  }
  setOrbitTarget(selectedKey ?? null);
  refs.orbitKeyRef.current = selectedKey ?? null;
  restoreView(refs.savedViewRef.current, stage, worldCenter);

  const unbindLights = bindCellLightOrbit(controls, lightRig, () => refs.lightSettingsRef.current);
  setLightWire(lightRig, selectedKey ? refByKey.get(selectedKey) ?? null : null);

  const tools = createViewportTools({ stage, content, transformControls, refs, world, setGizmoMode });
  const runViewAction = createViewActions({
    stage, content, selection, refs, raycaster: picker.raycaster, geometry: props.geometry,
    applyMode: tools.applyMode, pointer: picking.pointer, pickRefAt: picker.pickRefAt,
  });
  const detachKeys = attachViewportKeys({
    paneActiveRef: refs.paneActiveRef, ghost: placing.ghost, controls, heldAxes: tools.heldAxes,
    setSpaceHeld: v => { spaceHeld = v; }, isSpaceHeld: () => spaceHeld,
    applyTools: tools.applyTools, applyMode: tools.applyMode, runViewAction,
    onDeleteSelectedRef: refs.onDeleteSelectedRef, onDuplicateSelectedRef: refs.onDuplicateSelectedRef,
    onUnhideAllRef: refs.onUnhideAllRef, onHideSelectedRef: refs.onHideSelectedRef, onSelectRef: refs.onSelectRef,
    onToggleMarkersRef: refs.onToggleMarkersRef, selectedKeyRef, focusOn, topDownOn,
  });
  refs.overlaysRebuildRef.current = tools.rebuildOverlays;
  tools.rebuildOverlays();
  return { gizmo, picking, placing, detachMarquee, detachKeys, unbindLights, tools, focusOn };
}

function startRenderLoop(
  { mount, scene, camera, renderer, controls }: CellStage,
  { billboardGroups, worldCenter, skyDome }: CellContent,
  { paneActiveRef, hiddenRefsRef, setLoopActiveRef }: ViewportRefs,
  world: CellWorld,
  isCancelled: () => boolean,
): () => void {
  const updateBillboards = createBillboardUpdater(billboardGroups, camera, worldCenter);
  let raf = 0;
  const animate = () => {
    if (isCancelled() || !paneActiveRef.current) { raf = 0; return; }
    controls.update();
    world.stream()?.follow(controls.target);
    updateBillboards(hiddenRefsRef.current);
    if (skyDome.mesh.visible) { skyDome.mesh.position.copy(camera.position); skyDome.mesh.scale.setScalar(camera.far * 0.5); }
    renderer.render(scene, camera);
    raf = requestAnimationFrame(animate);
  };
  setLoopActiveRef.current = active => {
    if (!active) {
      if (raf) { cancelAnimationFrame(raf); raf = 0; }
    } else if (!isCancelled() && !raf) {
      animate();
    }
  };
  if (paneActiveRef.current) animate();

  const onResize = () => {
    if (!mount) return;
    const w = mount.clientWidth || 600, h = mount.clientHeight || 400;
    camera.aspect = w / h; camera.updateProjectionMatrix(); renderer.setSize(w, h);
  };
  const ro = new ResizeObserver(onResize);
  ro.observe(mount);
  return () => {
    setLoopActiveRef.current = () => {};
    cancelAnimationFrame(raf);
    ro.disconnect();
  };
}

function disposeCellStage(
  { mount, scene, renderer, controls }: CellStage,
  { disposables, detachWorld, textures, geometryCache }: CellContent,
): void {
  controls.dispose();
  disposables.forEach(d => d.dispose());
  detachWorld();
  textures.release();
  disposeSceneObjects(scene, new Set(geometryCache.values()));
  renderer.renderLists.dispose();
  if (renderer.domElement.parentElement === mount) mount.removeChild(renderer.domElement);
}

function mountCellScene(
  mount: HTMLDivElement, refs: ViewportRefs, props: CellViewportProps, world: CellWorld,
  setGizmoMode: (mode: GizmoMode) => void,
): (() => void) | undefined {
  let cancelled = false;
  const isCancelled = () => cancelled;
  const stage = createCellStage(mount, refs);
  if (!stage) { refs.savedViewRef.current = null; return undefined; }
  const content = buildCellContent(stage, props, refs, world, isCancelled);
  const { scene, camera, renderer, controls } = stage;
  const { worldCenter, meshEntries, keyToInstances } = content;
  frameScene(stage, content.radius);

  const selection = createSelectionSync(scene, content, refs);
  refs.selectionSyncRef.current = () => selection.syncHighlights();
  const input = attachCellInput({ stage, content, selection, refs, props, world }, setGizmoMode);

  applyCellVisibility(meshEntries, props.hiddenTypes, refs.lightSettingsRef.current.layers);
  selection.syncHighlights();
  applyHidden(keyToInstances, props.hiddenRefs, worldCenter);
  input.gizmo.attachGizmoTo(props.selectedKey ?? null);

  const detachScene = refs.onSceneReadyRef.current?.({
    scene, camera, canvas: renderer.domElement, controls, worldCenter, paneActive: () => refs.paneActiveRef.current, focus: input.focusOn,
  });
  const stopLoop = startRenderLoop(stage, content, refs, world, isCancelled);

  return () => {
    cancelled = true;
    stopLoop();
    input.picking.detach();
    input.placing.detachHover();
    input.detachMarquee();
    input.detachKeys();
    input.tools.dispose();
    refs.modeApiRef.current = () => {};
    refs.applyToolsRef.current = () => {};
    refs.selectionSyncRef.current = () => {};
    refs.overlaysRebuildRef.current = () => {};
    detachScene?.();
    input.unbindLights();
    refs.lightRigRef.current = null;
    refs.skyDomeRef.current = null;
    refs.savedViewRef.current = captureView(stage, refs.worldCenterRef.current);
    input.gizmo.transformControls.dispose();
    disposeCellStage(stage, content);
    refs.meshEntriesRef.current = [];
    refs.gizmoAttachRef.current = null;
    input.placing.detach();
    if (props.placementApiRef) props.placementApiRef.current = null;
  };
}

export function useCellViewportScene(
  refs: ViewportRefs, props: CellViewportProps, world: CellWorld, setGizmoMode: (mode: GizmoMode) => void,
): void {
  const { references, geometry, loadTexture, lighting, worldspace } = props;
  const hasWorldspace = Boolean(worldspace);
  useEffect(() => {
    const { mountRef, savedViewRef } = refs;
    const mount = mountRef.current;
    if (!mount) { savedViewRef.current = null; return; }
    return mountCellScene(mount, refs, props, world, setGizmoMode);
  }, [references, geometry, loadTexture, lighting, hasWorldspace, world]);
}
