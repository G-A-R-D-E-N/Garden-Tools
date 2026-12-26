import * as THREE from 'three';

export type PaintPoint = { x: number; y: number; z: number };
export type PaintStroke = (points: PaintPoint[]) => void;

const DOWN = new THREE.Vector3(0, 0, -1);
const RAY_TOP = 1e6;

// Requires: x and y are scene-local; the result is the scene-local height of the highest terrain or reference surface below.
export function groundHeightAt(raycaster: THREE.Raycaster, targets: THREE.Object3D[], x: number, y: number): number | null {
  raycaster.set(new THREE.Vector3(x, y, RAY_TOP), DOWN);
  const hit = raycaster.intersectObjects(targets, false).find(h => h.instanceId != null || h.object.userData.terrainCell);
  return hit ? hit.point.z : null;
}

export function worldGroundAt(raycaster: THREE.Raycaster, targets: THREE.Object3D[], center: THREE.Vector3, x: number, y: number): number | null {
  const z = groundHeightAt(raycaster, targets, x - center.x, y - center.y);
  return z === null ? null : z + center.z;
}

export function terrainMeshes(scene: THREE.Object3D): THREE.Object3D[] {
  const found: THREE.Object3D[] = [];
  scene.traverse(object => { if (object.userData.terrainCell) found.push(object); });
  return found;
}

// Invariant: while a stroke is held the orbit controls are off, and they are always turned back on when the button is released or lost.
export function attachPaintStroke({ dom, controls, pointAt, handler, blocked }: {
  dom: HTMLElement;
  controls: { enabled: boolean };
  pointAt: (clientX: number, clientY: number) => PaintPoint | null;
  handler: () => PaintStroke | null;
  blocked: () => boolean;
}): () => void {
  let points: PaintPoint[] | null = null;
  const add = (e: PointerEvent) => {
    const point = points && pointAt(e.clientX, e.clientY);
    if (point) points!.push(point);
  };
  const onDown = (e: PointerEvent) => {
    if (e.button !== 0 || e.shiftKey || blocked() || !handler()) return;
    controls.enabled = false;
    points = [];
    add(e);
  };
  const finish = (send: boolean) => {
    const stroke = points;
    points = null;
    if (!stroke) return;
    controls.enabled = true;
    const paint = handler();
    if (send && paint && stroke.length > 0) paint(stroke);
  };
  const onUp = () => finish(true);
  const onCancel = () => finish(false);
  dom.addEventListener('pointerdown', onDown);
  window.addEventListener('pointermove', add);
  window.addEventListener('pointerup', onUp);
  window.addEventListener('pointercancel', onCancel);
  return () => {
    dom.removeEventListener('pointerdown', onDown);
    window.removeEventListener('pointermove', add);
    window.removeEventListener('pointerup', onUp);
    window.removeEventListener('pointercancel', onCancel);
  };
}
