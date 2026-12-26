import * as THREE from 'three';
import type { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { refScale, type CellPlacedReference } from './cellViewportScene';
import type { SavedView } from './cellViewportTypes';

type View = { camera: THREE.PerspectiveCamera; controls: OrbitControls };

export function frameScene({ camera, controls }: View, radius: number): void {
  controls.target.set(0, 0, 0);
  camera.near = Math.max(radius / 500, 0.1);
  camera.far = Math.max(radius * 50, 260_000);
  camera.position.set(radius * 1.2, -radius * 1.4, radius * 0.9);
  camera.updateProjectionMatrix();
  controls.update();
}

type Targets = {
  refByKey: Map<string, CellPlacedReference>;
  worldCenter: THREE.Vector3;
  modelBBox: Map<string, THREE.Box3>;
  scolBBox: Map<string, THREE.Box3>;
};

export function createCameraActions({ camera, controls }: View, { refByKey, worldCenter, modelBBox, scolBBox }: Targets) {
  const _v = new THREE.Vector3();
  const radiusOf = (r: CellPlacedReference) => {
    const box = (r.modelPath ? modelBBox.get(r.modelPath) : undefined) ?? scolBBox.get(r.formKey);
    const rad = box ? box.getSize(_v).length() * 0.5 * refScale(r.scale) : 60;
    return Math.max(rad, 30);
  };
  const focusOn = (k: string | null) => {
    const r = k ? refByKey.get(k) : undefined;
    if (!r) return;
    const c = new THREE.Vector3(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
    const dist = radiusOf(r) * 3;
    controls.target.copy(c);
    camera.position.set(c.x + dist * 0.8, c.y - dist, c.z + dist * 0.6);
    camera.near = Math.max(dist / 500, 0.05); camera.far = dist * 200;
    camera.updateProjectionMatrix(); controls.update();
  };
  const topDownOn = (k: string | null) => {
    const r = k ? refByKey.get(k) : undefined;
    if (!r) return;
    const c = new THREE.Vector3(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
    const dist = radiusOf(r) * 3;
    controls.target.copy(c);
    camera.position.set(c.x, c.y - 0.001, c.z + dist);
    camera.updateProjectionMatrix(); controls.update();
  };
  const setOrbitTarget = (k: string | null) => {
    const r = k ? refByKey.get(k) : undefined;
    if (r) controls.target.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
    else controls.target.set(0, 0, 0);
    controls.update();
  };
  const viewCentre = () => ({
    x: controls.target.x + worldCenter.x, y: controls.target.y + worldCenter.y, z: controls.target.z + worldCenter.z,
  });
  return { focusOn, topDownOn, setOrbitTarget, viewCentre };
}

export function restoreView(saved: SavedView | null, { camera, controls }: View, worldCenter: THREE.Vector3): void {
  if (!saved) return;
  camera.position.copy(saved.position).sub(worldCenter);
  controls.target.copy(saved.target).sub(worldCenter);
  camera.near = saved.near;
  camera.far = saved.far;
  camera.updateProjectionMatrix();
  controls.update();
}

export function captureView({ camera, controls }: View, worldCenter: THREE.Vector3): SavedView {
  return {
    position: camera.position.clone().add(worldCenter),
    target: controls.target.clone().add(worldCenter),
    near: camera.near,
    far: camera.far,
  };
}
