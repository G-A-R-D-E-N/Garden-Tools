import * as THREE from 'three';
import type { TransformControls } from 'three/addons/controls/TransformControls.js';
import {
  attachDropTarget, attachPaintStroke, primaryOf, terrainMeshes, toggleSelection, worldGroundAt, type ScreenPoint,
} from './cellViewportInteraction';
import {
  fetchGhostGeometry, GhostController, isMeshPickable, type CellPlacedReference, type InstanceRef,
} from './cellViewportScene';
import type { CellStage, CellContent } from './cellViewportSetup';
import type { CellWorld } from './cellViewportTypes';
import type { ViewportRefs } from './useCellViewportRefs';

export function createPicker(
  { scene, camera, renderer }: CellStage,
  { pickables, worldCenter, groundZ }: CellContent,
) {
  const raycaster = new THREE.Raycaster();
  const ndc = new THREE.Vector2();
  const groundPlane = new THREE.Plane(new THREE.Vector3(0, 0, 1), -groundZ);
  const castAt = (clientX: number, clientY: number) => {
    const rect = renderer.domElement.getBoundingClientRect();
    ndc.x = ((clientX - rect.left) / rect.width) * 2 - 1;
    ndc.y = -((clientY - rect.top) / rect.height) * 2 + 1;
    raycaster.setFromCamera(ndc, camera);
    return raycaster.intersectObjects(pickables.filter(isMeshPickable), false).find(h => h.instanceId != null);
  };
  const pickHitAt = (clientX: number, clientY: number): { ref: CellPlacedReference; distance: number } | null => {
    const hit = castAt(clientX, clientY);
    const ref = hit?.instanceId == null ? undefined : (hit.object.userData.refs as CellPlacedReference[] | undefined)?.[hit.instanceId];
    return hit && ref ? { ref, distance: hit.distance } : null;
  };
  const pickRefAt = (clientX: number, clientY: number) => pickHitAt(clientX, clientY)?.ref ?? null;
  const pointAt = (clientX: number, clientY: number) => {
    const hit = castAt(clientX, clientY);
    const local = hit ? hit.point : raycaster.ray.intersectPlane(groundPlane, new THREE.Vector3());
    return local ? { x: local.x + worldCenter.x, y: local.y + worldCenter.y, z: local.z + worldCenter.z } : null;
  };
  const toScene = (p: { x: number; y: number; z: number }) =>
    new THREE.Vector3(p.x - worldCenter.x, p.y - worldCenter.y, p.z - worldCenter.z);
  const groundAt = (x: number, y: number) => worldGroundAt(raycaster, [...terrainMeshes(scene), ...pickables.filter(isMeshPickable)], worldCenter, x, y);
  return { raycaster, pickHitAt, pickRefAt, pointAt, toScene, groundAt };
}

export type CellPicker = ReturnType<typeof createPicker>;

type PickContext = {
  dom: HTMLCanvasElement;
  picker: CellPicker;
  transformControls: TransformControls;
  refs: ViewportRefs;
  world: CellWorld;
  selectionKeys: () => string[];
};

export function attachPickListeners({ dom, picker, transformControls, refs, world, selectionKeys }: PickContext) {
  const { paintRef, onSelectManyRef, onSelectRef, onNeighbourReferenceOpenRef, onReferenceDoubleClickRef } = refs;
  let downX = 0, downY = 0, downT = 0;
  const onPointerDown = (e: PointerEvent) => { downX = e.clientX; downY = e.clientY; downT = e.timeStamp; };
  const onPointerUp = (e: PointerEvent) => {
    if (transformControls.dragging || paintRef.current) return;
    if (e.button !== 0) return;
    if (Math.hypot(e.clientX - downX, e.clientY - downY) > 5 || e.timeStamp - downT > 400) return;
    const picked = picker.pickRefAt(e.clientX, e.clientY);
    if ((e.ctrlKey || e.metaKey) && onSelectManyRef.current) {
      if (!picked) return;
      const next = toggleSelection(selectionKeys(), picked.formKey);
      onSelectManyRef.current(next, primaryOf(next, picked.formKey));
      return;
    }
    onSelectRef.current?.(picked);
  };
  const onRefDblClick = (e: MouseEvent) => {
    if (transformControls.dragging) return;
    const own = picker.pickHitAt(e.clientX, e.clientY);
    const around = onNeighbourReferenceOpenRef.current ? world.stream()?.pickNeighbour(picker.raycaster) : null;
    if (around && (!own || around.distance < own.distance)) {
      onNeighbourReferenceOpenRef.current?.(around.reference, around.grid);
      return;
    }
    const ref = own?.ref;
    if (!ref) return;
    onSelectRef.current?.(ref);
    onReferenceDoubleClickRef.current?.(ref);
  };
  dom.addEventListener('pointerdown', onPointerDown);
  dom.addEventListener('pointerup', onPointerUp);
  dom.addEventListener('dblclick', onRefDblClick);
  const pointer = { x: -1, y: -1 };
  const onPointerMove = (e: PointerEvent) => { pointer.x = e.clientX; pointer.y = e.clientY; };
  dom.addEventListener('pointermove', onPointerMove);
  const detach = () => {
    dom.removeEventListener('pointerdown', onPointerDown);
    dom.removeEventListener('pointerup', onPointerUp);
    dom.removeEventListener('dblclick', onRefDblClick);
    dom.removeEventListener('pointermove', onPointerMove);
  };
  return { pointer, detach };
}

type ScreenTargets = {
  refByKey: Map<string, CellPlacedReference>;
  keyToInstances: Map<string, InstanceRef[]>;
  worldCenter: THREE.Vector3;
};

export function refScreenPointsOf(
  { camera, renderer }: CellStage,
  { refByKey, keyToInstances, worldCenter }: ScreenTargets,
  hidden: ReadonlySet<string> | undefined,
): ScreenPoint[] {
  const rect = renderer.domElement.getBoundingClientRect();
  const v = new THREE.Vector3();
  const points: ScreenPoint[] = [];
  for (const [key, r] of refByKey) {
    if (hidden?.has(key)) continue;
    if (!keyToInstances.get(key)?.some(e => isMeshPickable(e.mesh as THREE.Mesh))) continue;
    v.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z).project(camera);
    if (v.z < -1 || v.z > 1) continue;
    points.push({ key, x: rect.left + ((v.x + 1) / 2) * rect.width, y: rect.top + ((1 - v.y) / 2) * rect.height });
  }
  return points;
}

export function attachPlacement(
  { mount, scene, renderer, controls }: CellStage,
  picker: CellPicker,
  transformControls: TransformControls,
  { ghostRef, paintRef, onPlaceDropRef, onDropLogRef }: ViewportRefs,
) {
  const dom = renderer.domElement;
  const ghost = new GhostController(scene, fetchGhostGeometry);
  ghostRef.current = ghost;
  const detachPaint = attachPaintStroke({ dom, controls, pointAt: picker.pointAt,
    handler: () => paintRef.current, blocked: () => transformControls.axis !== null });
  let hover: { x: number; y: number } | null = null;
  const trackHover = (e: PointerEvent) => { hover = { x: e.clientX, y: e.clientY }; };
  const clearHover = () => { hover = null; };
  dom.addEventListener('pointermove', trackHover);
  dom.addEventListener('pointerleave', clearHover);
  const cursorPoint = () => (hover ? picker.pointAt(hover.x, hover.y) : null);
  const detachDrop = attachDropTarget({
    mount,
    ghost,
    pointAt: picker.pointAt,
    toScene: picker.toScene,
    sink: () => ({ placeDrop: onPlaceDropRef.current, log: onDropLogRef.current }),
  });
  const detachHover = () => {
    dom.removeEventListener('pointermove', trackHover);
    dom.removeEventListener('pointerleave', clearHover);
  };
  const detach = () => {
    detachDrop();
    detachPaint();
    ghost.dispose();
    ghostRef.current = null;
  };
  return { ghost, cursorPoint, detachHover, detach };
}
