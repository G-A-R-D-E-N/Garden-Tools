import * as THREE from 'three';
import type { CellPlacedReference } from '../../../core/backend';

export const CELL_SIZE = 4096;
export const WATER_NONE_LIMIT = 1e8;

const RADIUS_COLOUR = 0xffd24a;
const BORDER_COLOUR = 0x59ff9a;
const WATER_COLOUR = 0x3a8fd6;

export function validWaterHeight(value: unknown): number | null {
  return typeof value === 'number' && Number.isFinite(value) && Math.abs(value) < WATER_NONE_LIMIT ? value : null;
}

export function buildLightRadii(refs: readonly CellPlacedReference[], worldCenter: THREE.Vector3): THREE.Group | null {
  const lit = refs.filter(r => r.light && r.light.radius > 0);
  if (lit.length === 0) return null;
  const group = new THREE.Group();
  const geo = new THREE.SphereGeometry(1, 20, 12);
  const mat = new THREE.MeshBasicMaterial({ color: RADIUS_COLOUR, wireframe: true, transparent: true, opacity: 0.35, depthWrite: false });
  for (const r of lit) {
    const sphere = new THREE.Mesh(geo, mat);
    sphere.position.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
    sphere.scale.setScalar(r.light?.radius ?? 1);
    group.add(sphere);
  }
  group.userData.dispose = () => { geo.dispose(); mat.dispose(); };
  return group;
}

export function buildCellBorders(
  gridX: number | null | undefined, gridY: number | null | undefined, worldCenter: THREE.Vector3, zLow: number, zHigh: number,
): THREE.LineSegments | null {
  if (gridX == null || gridY == null) return null;
  const x0 = gridX * CELL_SIZE - worldCenter.x, x1 = x0 + CELL_SIZE;
  const y0 = gridY * CELL_SIZE - worldCenter.y, y1 = y0 + CELL_SIZE;
  const a = zLow - worldCenter.z, b = zHigh - worldCenter.z;
  const corners: [number, number][] = [[x0, y0], [x1, y0], [x1, y1], [x0, y1]];
  const points: number[] = [];
  for (let i = 0; i < 4; i++) {
    const [cx, cy] = corners[i];
    const [nx, ny] = corners[(i + 1) % 4];
    points.push(cx, cy, a, nx, ny, a, cx, cy, b, nx, ny, b, cx, cy, a, cx, cy, b);
  }
  const geo = new THREE.BufferGeometry();
  geo.setAttribute('position', new THREE.Float32BufferAttribute(points, 3));
  const mat = new THREE.LineBasicMaterial({ color: BORDER_COLOUR, transparent: true, opacity: 0.7 });
  const lines = new THREE.LineSegments(geo, mat);
  lines.userData.dispose = () => { geo.dispose(); mat.dispose(); };
  return lines;
}

export function buildWaterPlane(
  height: number | null, bounds: { minX: number; minY: number; maxX: number; maxY: number }, worldCenter: THREE.Vector3,
): THREE.Mesh | null {
  if (height === null) return null;
  const w = Math.max(bounds.maxX - bounds.minX, 1), h = Math.max(bounds.maxY - bounds.minY, 1);
  const geo = new THREE.PlaneGeometry(w, h);
  const mat = new THREE.MeshBasicMaterial({
    color: WATER_COLOUR, transparent: true, opacity: 0.3, side: THREE.DoubleSide, depthWrite: false,
  });
  const plane = new THREE.Mesh(geo, mat);
  plane.position.set(
    (bounds.minX + bounds.maxX) / 2 - worldCenter.x, (bounds.minY + bounds.maxY) / 2 - worldCenter.y, height - worldCenter.z,
  );
  plane.userData.dispose = () => { geo.dispose(); mat.dispose(); };
  return plane;
}

export function waterBounds(
  gridX: number | null | undefined, gridY: number | null | undefined, extent: { minX: number; minY: number; maxX: number; maxY: number },
): { minX: number; minY: number; maxX: number; maxY: number } {
  if (gridX != null && gridY != null) {
    return { minX: gridX * CELL_SIZE, minY: gridY * CELL_SIZE, maxX: (gridX + 1) * CELL_SIZE, maxY: (gridY + 1) * CELL_SIZE };
  }
  const padX = Math.max((extent.maxX - extent.minX) * 0.25, 256), padY = Math.max((extent.maxY - extent.minY) * 0.25, 256);
  return { minX: extent.minX - padX, minY: extent.minY - padY, maxX: extent.maxX + padX, maxY: extent.maxY + padY };
}

export function disposeOverlay(obj: THREE.Object3D | null | undefined): void {
  if (!obj) return;
  (obj.userData.dispose as (() => void) | undefined)?.();
  obj.removeFromParent();
}
