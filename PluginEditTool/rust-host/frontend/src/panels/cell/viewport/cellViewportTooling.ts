import type * as THREE from 'three';
import type { TransformControls } from 'three/addons/controls/TransformControls.js';
import {
  angleSnapRadians, axisVisibility, withToolValue,
  type AxisKey, type CellToolFlag, type CellViewAction, type GizmoMode,
} from './cellViewportInteraction';
import {
  buildCellBorders, buildLightRadii, buildWaterPlane, createCollisionOverlay, disposeOverlay, dropSelectionToGroundOp,
  settleSelectionOp, snapSelectionOrientationOp, targetCentroid as calcTargetCentroid, validWaterHeight, waterBounds,
  type CellGeoMap, type CellPlacedReference, type CollisionOverlay,
} from './cellViewportScene';
import type { SelectionSync } from './cellViewportHighlights';
import type { CellContent, CellStage } from './cellViewportSetup';
import type { CellWorld } from './cellViewportTypes';
import type { ViewportRefs } from './useCellViewportRefs';

type ToolContext = {
  stage: CellStage;
  content: CellContent;
  transformControls: TransformControls;
  refs: ViewportRefs;
  world: CellWorld;
  setGizmoMode: (mode: GizmoMode) => void;
};

export function createViewportTools({ stage, content, transformControls, refs, world, setGizmoMode }: ToolContext) {
  const { scene } = stage;
  const { worldCenter, posBounds, byModel, lightRefs } = content;
  const { loadCollisionRef, toolsRef, gizmoModeRef, applyToolsRef, modeApiRef, cellGridRef, waterHeightRef } = refs;
  const lightRadiiObj = buildLightRadii(lightRefs, worldCenter);
  if (lightRadiiObj) { lightRadiiObj.visible = false; scene.add(lightRadiiObj); }
  let bordersObj: THREE.LineSegments | null = null;
  let waterObj: THREE.Mesh | null = null;
  const collisionOverlay: CollisionOverlay = createCollisionOverlay(
    scene, worldCenter, p => loadCollisionRef.current ? loadCollisionRef.current(p) : Promise.resolve(null));
  const modelRefs = new Map<string, CellPlacedReference[]>();
  for (const g of byModel.values()) {
    const list = modelRefs.get(g.path);
    if (list) list.push(...g.refs); else modelRefs.set(g.path, [...g.refs]);
  }
  collisionOverlay.setModels(modelRefs);
  const heldAxes = new Set<AxisKey>();
  const applyTools = () => {
    const t = toolsRef.current;
    transformControls.setSpace(t.space);
    transformControls.rotationSnap = angleSnapRadians(t.snapAngle, t.angleStep);
    const vis = gizmoModeRef.current === 'scale' ? { x: true, y: true, z: true } : axisVisibility(heldAxes);
    transformControls.showX = vis.x;
    transformControls.showY = vis.y;
    transformControls.showZ = vis.z;
    if (lightRadiiObj) lightRadiiObj.visible = t.lightRadius;
    collisionOverlay.setVisible(t.collision);
    if (bordersObj) bordersObj.visible = t.borders;
    if (waterObj) waterObj.visible = t.water;
    world.stream()?.setRange(t.worldRange, t.distantLand);
  };
  applyToolsRef.current = applyTools;
  const applyMode = (mode: GizmoMode) => {
    gizmoModeRef.current = mode;
    transformControls.setMode(mode);
    setGizmoMode(mode);
    applyTools();
  };
  modeApiRef.current = applyMode;
  const rebuildOverlays = () => {
    disposeOverlay(bordersObj);
    disposeOverlay(waterObj);
    const grid = cellGridRef.current;
    const known = !posBounds.isEmpty();
    bordersObj = buildCellBorders(
      grid?.x, grid?.y, worldCenter, known ? posBounds.min.z - 512 : 0, known ? posBounds.max.z + 512 : 4096);
    waterObj = buildWaterPlane(
      validWaterHeight(waterHeightRef.current),
      waterBounds(grid?.x, grid?.y, known
        ? { minX: posBounds.min.x, minY: posBounds.min.y, maxX: posBounds.max.x, maxY: posBounds.max.y }
        : { minX: 0, minY: 0, maxX: 0, maxY: 0 }),
      worldCenter);
    if (bordersObj) scene.add(bordersObj);
    if (waterObj) scene.add(waterObj);
    applyTools();
  };
  const dispose = () => {
    disposeOverlay(lightRadiiObj);
    disposeOverlay(bordersObj);
    disposeOverlay(waterObj);
    collisionOverlay.dispose();
  };
  return { heldAxes, applyTools, applyMode, rebuildOverlays, dispose };
}

type ActionContext = {
  stage: CellStage;
  content: CellContent;
  selection: SelectionSync;
  refs: ViewportRefs;
  raycaster: THREE.Raycaster;
  geometry: CellGeoMap;
  applyMode: (mode: GizmoMode) => void;
  pointer: { x: number; y: number };
  pickRefAt: (clientX: number, clientY: number) => CellPlacedReference | null;
};

export function createViewActions(ctx: ActionContext): (action: CellViewAction) => void {
  const { stage, content, selection, refs, raycaster, geometry, applyMode, pointer, pickRefAt } = ctx;
  const { camera, controls } = stage;
  const { refByKey, worldCenter, solidMeshes, modelBBox, scolBBox } = content;
  const { selectionKeys, commitTransforms } = selection;
  const { toolsRef, setToolsRef, onDropLogRef } = refs;
  const setTool = (key: CellToolFlag, value: boolean) => setToolsRef.current(withToolValue(toolsRef.current, key, value));
  const selectionOpsCtx = () => ({
    refByKey, worldCenter, solidMeshes, modelBBox, scolBBox, raycaster, geometry, selectionKeys, commitTransforms,
    log: onDropLogRef.current,
  });
  const centerOnSelection = () => {
    const keys = selectionKeys();
    if (keys.length === 0) return;
    const delta = calcTargetCentroid(keys, refByKey, worldCenter).sub(controls.target);
    controls.target.add(delta);
    camera.position.add(delta);
    controls.update();
  };
  const snapSelectionOrientation = () => {
    if (pointer.x < 0) return;
    snapSelectionOrientationOp(selectionOpsCtx(), pickRefAt(pointer.x, pointer.y));
  };
  return (a: CellViewAction) => {
    const t = toolsRef.current;
    if (a.kind === 'mode') applyMode(a.mode);
    else if (a.kind === 'snapGrid') setTool('snapGrid', !t.snapGrid);
    else if (a.kind === 'snapAngle') setTool('snapAngle', !t.snapAngle);
    else if (a.kind === 'borders') setTool('borders', !t.borders);
    else if (a.kind === 'space') setToolsRef.current(withToolValue(t, 'space', t.space === 'local' ? 'world' : 'local'));
    else if (a.kind === 'center') centerOnSelection();
    else if (a.kind === 'dropGround') dropSelectionToGroundOp(selectionOpsCtx());
    else if (a.kind === 'settle') settleSelectionOp(selectionOpsCtx());
    else snapSelectionOrientation();
  };
}
