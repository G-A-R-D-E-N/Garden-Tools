import * as THREE from 'three';

export type Vec3 = { x: number; y: number; z: number };
export type GizmoSpace = 'world' | 'local';

export const GRID_SIZE_DEFAULT = 16;
export const GRID_SIZE_MIN = 0.01;
export const GRID_SIZE_MAX = 4096;
const MOVED_EPSILON = 1e-6;
export const ANGLE_STEP_DEFAULT = 15;
export const ANGLE_STEP_MIN = 0.1;
export const ANGLE_STEP_MAX = 180;

export function snapValue(value: number, step: number): number {
  if (!(step > 0) || !Number.isFinite(value)) return value;
  return Math.round(value / step) * step + 0;
}

export function snapPoint(p: Vec3, step: number): Vec3 {
  return { x: snapValue(p.x, step), y: snapValue(p.y, step), z: snapValue(p.z, step) };
}

const _delta = new THREE.Vector3();
const _inv = new THREE.Quaternion();
const _quat = new THREE.Quaternion();

export function snapMove(
  start: Vec3, current: Vec3, space: GizmoSpace, quat: { x: number; y: number; z: number; w: number } | null, step: number,
): Vec3 {
  if (!(step > 0)) return { ...current };
  if (space === 'world' || !quat) {
    const axis = (from: number, to: number) => Math.abs(to - from) < MOVED_EPSILON ? from : snapValue(to, step);
    return { x: axis(start.x, current.x), y: axis(start.y, current.y), z: axis(start.z, current.z) };
  }
  _quat.set(quat.x, quat.y, quat.z, quat.w);
  _inv.copy(_quat).invert();
  _delta.set(current.x - start.x, current.y - start.y, current.z - start.z).applyQuaternion(_inv);
  _delta.set(snapValue(_delta.x, step), snapValue(_delta.y, step), snapValue(_delta.z, step)).applyQuaternion(_quat);
  return { x: start.x + _delta.x, y: start.y + _delta.y, z: start.z + _delta.z };
}

export function angleSnapRadians(enabled: boolean, stepDegrees: number): number | null {
  return enabled && stepDegrees > 0 ? THREE.MathUtils.degToRad(stepDegrees) : null;
}
