import * as THREE from 'three';
import { refRotation, refScale } from './cellInstances';

export interface PoseVec { x: number; y: number; z: number }
export interface RefPose { position: PoseVec; rotation: PoseVec; scale: number }

const _euler = new THREE.Euler();

export function poseQuaternion(rotation: PoseVec, out: THREE.Quaternion = new THREE.Quaternion()): THREE.Quaternion {
  return out.setFromEuler(refRotation(rotation.x, rotation.y, rotation.z, _euler));
}

export function quaternionToRotation(q: THREE.Quaternion): PoseVec {
  _euler.setFromQuaternion(q, 'XYZ');
  return { x: 0 - _euler.x, y: 0 - _euler.y, z: 0 - _euler.z };
}

const _oldQ = new THREE.Quaternion();
const _delta = new THREE.Quaternion();
const _memberQ = new THREE.Quaternion();
const _offset = new THREE.Vector3();

export function applyPivotDelta(
  member: RefPose,
  oldPivot: { position: PoseVec; quaternion: THREE.Quaternion },
  newPivot: { position: PoseVec; quaternion: THREE.Quaternion },
  scaleRatio: number,
): RefPose {
  _oldQ.copy(oldPivot.quaternion).invert();
  _delta.copy(newPivot.quaternion).multiply(_oldQ);
  _offset.set(
    member.position.x - oldPivot.position.x, member.position.y - oldPivot.position.y, member.position.z - oldPivot.position.z,
  ).applyQuaternion(_delta);
  _memberQ.copy(_delta).multiply(poseQuaternion(member.rotation));
  const turned = Math.abs(_delta.w) < 1 - 1e-9;
  return {
    position: {
      x: newPivot.position.x + _offset.x, y: newPivot.position.y + _offset.y, z: newPivot.position.z + _offset.z,
    },
    rotation: turned ? quaternionToRotation(_memberQ) : { ...member.rotation },
    scale: scaleRatio === 1 ? member.scale : refScale(member.scale) * scaleRatio,
  };
}

export function uniformScaleFactor(scale: PoseVec): number {
  const dx = scale.x - 1, dy = scale.y - 1, dz = scale.z - 1;
  const ax = Math.abs(dx), ay = Math.abs(dy), az = Math.abs(dz);
  const factor = ax >= ay && ax >= az ? scale.x : ay >= az ? scale.y : scale.z;
  return Number.isFinite(factor) && factor > 0 ? factor : 1;
}

export function poseKey(p: RefPose): string {
  return [p.position.x, p.position.y, p.position.z, p.rotation.x, p.rotation.y, p.rotation.z, p.scale].join(',');
}
