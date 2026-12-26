import * as THREE from 'three';
import type { CellPlacedReference } from '../../../core/backend';
import { isMeshPickable } from './cellTextureLoad';
import { DROP_LIFT, bottomOffsetOf, dropPositionZ, dropToGroundZ } from '../../../util/cellDropGround';
import { poseKey, poseQuaternion } from '../../../util/cellGroupTransform';
import { refScale } from '../../../util/cellInstances';
import { settleAll } from '../../../util/cellSettle';
import type { CellGeoMap } from './cellGeometry';

export interface SelectionOpsContext {
  refByKey: Map<string, CellPlacedReference>;
  worldCenter: THREE.Vector3;
  solidMeshes: THREE.Mesh[];
  modelBBox: Map<string, THREE.Box3>;
  scolBBox: Map<string, THREE.Box3>;
  raycaster: THREE.Raycaster;
  geometry: CellGeoMap;
  selectionKeys: () => string[];
  commitTransforms: (refs: CellPlacedReference[]) => void;
  log?: (line: string) => void;
}

const skipChosen = (chosen: Set<string>) => (h: THREE.Intersection) => {
  const owner = (h.object.userData.refs as CellPlacedReference[] | undefined)?.[h.instanceId ?? -1];
  return h.instanceId == null || !owner || chosen.has(owner.formKey);
};

export function targetCentroid(
  keys: string[],
  refByKey: Map<string, CellPlacedReference>,
  worldCenter: THREE.Vector3,
): THREE.Vector3 {
  const c = new THREE.Vector3();
  for (const k of keys) {
    const r = refByKey.get(k);
    if (r) c.add(new THREE.Vector3(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z));
  }
  return c.divideScalar(Math.max(keys.length, 1));
}

export function dropSelectionToGroundOp(ctx: SelectionOpsContext): void {
  const keys = ctx.selectionKeys();
  if (keys.length === 0) return;
  const chosen = new Set(keys);
  const targets = ctx.solidMeshes.filter(isMeshPickable);
  const skip = skipChosen(chosen);
  const moved: CellPlacedReference[] = [];
  const pivot = new THREE.Vector3();
  const quat = new THREE.Quaternion();
  for (const k of keys) {
    const r = ctx.refByKey.get(k);
    if (!r) continue;
    pivot.set(r.position.x - ctx.worldCenter.x, r.position.y - ctx.worldCenter.y, r.position.z - ctx.worldCenter.z);
    const hitZ = dropToGroundZ(pivot, targets, skip, ctx.raycaster);
    if (hitZ === null) { ctx.log?.(`x drop to ground: nothing below ${r.editorId || r.formKey}`); continue; }
    const box = (r.modelPath ? ctx.modelBBox.get(r.modelPath) : undefined) ?? ctx.scolBBox.get(r.formKey);
    const z = dropPositionZ(hitZ, bottomOffsetOf(box, poseQuaternion(r.rotation, quat), refScale(r.scale))) + ctx.worldCenter.z;
    if (Math.abs(z - r.position.z) > 1e-3) moved.push({ ...r, position: { ...r.position, z } });
  }
  ctx.commitTransforms(moved);
}

export function settleSelectionOp(ctx: SelectionOpsContext): void {
  const keys = ctx.selectionKeys();
  const skip = skipChosen(new Set(keys));
  const targets = ctx.solidMeshes.filter(isMeshPickable);
  const probe = new THREE.Vector3();
  const ground = (x: number, y: number, fromZ: number) =>
    dropToGroundZ(probe.set(x, y, fromZ - DROP_LIFT), targets, skip, ctx.raycaster);
  ctx.commitTransforms(settleAll(keys.map(k => ctx.refByKey.get(k)), ctx.geometry, ctx.worldCenter, ground, ctx.log));
}

export function snapSelectionOrientationOp(
  ctx: SelectionOpsContext,
  target: CellPlacedReference | null,
): void {
  const keys = ctx.selectionKeys();
  if (!target || keys.includes(target.formKey)) return;
  const moved: CellPlacedReference[] = [];
  for (const k of keys) {
    const r = ctx.refByKey.get(k);
    if (r && poseKey({ position: r.position, rotation: r.rotation, scale: 0 }) !== poseKey({ position: r.position, rotation: target.rotation, scale: 0 })) {
      moved.push({ ...r, rotation: { ...target.rotation } });
    }
  }
  ctx.commitTransforms(moved);
}
