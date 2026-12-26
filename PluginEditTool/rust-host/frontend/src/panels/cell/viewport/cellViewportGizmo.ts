import * as THREE from 'three';
import type { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { TransformControls } from 'three/addons/controls/TransformControls.js';
import type { CellPlacedReference } from '../../../core/backend';
import { growCullingSphere } from './cellSceneMeshes';
import { refRotation, refScale, type InstanceRef } from '../../../util/cellInstances';
import { snapMove } from '../../../util/cellSnap';
import type { CellToolSettings } from '../../../util/cellToolSettings';
import { applyPivotDelta, poseKey, uniformScaleFactor, type RefPose } from '../../../util/cellGroupTransform';
import type { GizmoMode } from '../../../util/cellViewKeys';

export interface GizmoWiringContext {
  scene: THREE.Scene;
  camera: THREE.PerspectiveCamera;
  domElement: HTMLCanvasElement;
  controls: OrbitControls;
  worldCenter: THREE.Vector3;
  refByKey: Map<string, CellPlacedReference>;
  keyToInstances: Map<string, InstanceRef[]>;
  selectedKeyRef: { current?: string | null };
  gizmoModeRef: { current: GizmoMode };
  toolsRef: { current: CellToolSettings };
  selectionKeys: () => string[];
  syncHighlights: (poses?: ReadonlyMap<string, CellPlacedReference>) => void;
  commitTransforms: (refs: CellPlacedReference[]) => void;
}

type DragStart = {
  members: Map<string, CellPlacedReference>; keys: Map<string, string>;
  pos: { x: number; y: number; z: number }; quat: THREE.Quaternion;
};

interface DragSession {
  ctx: GizmoWiringContext;
  anchor: THREE.Object3D;
  applyMesh: (formKey: string, r: CellPlacedReference) => void;
  drag: { start: DragStart | null; preview: Map<string, CellPlacedReference> | null };
}

const refPose = (r: CellPlacedReference): RefPose => ({ position: r.position, rotation: r.rotation, scale: r.scale });
const worldOf = (p: THREE.Vector3, c: THREE.Vector3) => ({ x: p.x + c.x, y: p.y + c.y, z: p.z + c.z });

function placeAnchor(anchor: THREE.Object3D, r: CellPlacedReference, worldCenter: THREE.Vector3) {
  anchor.position.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
  anchor.quaternion.setFromEuler(refRotation(r.rotation.x, r.rotation.y, r.rotation.z));
  anchor.scale.set(1, 1, 1);
}

function selectedRef(ctx: GizmoWiringContext) {
  const key = ctx.selectedKeyRef.current;
  const ref = key ? ctx.refByKey.get(key) : undefined;
  return key && ref ? { key, ref } : null;
}

function createMeshMover({ worldCenter, refByKey, keyToInstances }: GizmoWiringContext) {
  const _giCurM = new THREE.Matrix4();
  const _giCurPos = new THREE.Vector3();
  const _giCurQuat = new THREE.Quaternion();
  const _giCurScale = new THREE.Vector3();
  const _giNewPos = new THREE.Vector3();
  const _giNewQuat = new THREE.Quaternion();
  const _giRefScale = new THREE.Vector3();
  const _giNewM = new THREE.Matrix4();
  const appliedScale = new Map<string, number>();

  return (formKey: string, r: CellPlacedReference) => {
    const entries = keyToInstances.get(formKey);
    if (!entries || !r) return;
    _giNewPos.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
    _giNewQuat.setFromEuler(refRotation(r.rotation.x, r.rotation.y, r.rotation.z));
    const wantScale = refScale(r.scale);
    const ratio = wantScale / (appliedScale.get(formKey) ?? refScale(refByKey.get(formKey)?.scale ?? 1));
    appliedScale.set(formKey, wantScale);
    const dirty = new Set<THREE.InstancedMesh>();
    for (const e of entries) {
      if (e.billboard) continue;
      if (e.local) {
        _giRefScale.setScalar(wantScale);
        _giNewM.compose(_giNewPos, _giNewQuat, _giRefScale);
        _giNewM.multiply(e.local);
      } else {
        e.mesh.getMatrixAt(e.id, _giCurM);
        _giCurM.decompose(_giCurPos, _giCurQuat, _giCurScale);
        _giNewM.compose(_giNewPos, _giNewQuat, _giCurScale.multiplyScalar(ratio));
      }
      e.mesh.setMatrixAt(e.id, _giNewM);
      growCullingSphere(e.mesh, e.id);
      dirty.add(e.mesh);
    }
    for (const m of dirty) m.instanceMatrix.needsUpdate = true;
  };
}

function onObjectChange({ ctx, anchor, applyMesh, drag }: DragSession) {
  const { worldCenter } = ctx;
  const dragStart = drag.start;
  if (!selectedRef(ctx) || !dragStart) return;
  const mode = ctx.gizmoModeRef.current;
  const t = ctx.toolsRef.current;
  let ratio = 1;
  if (mode === 'scale') {
    ratio = uniformScaleFactor(anchor.scale);
    anchor.scale.setScalar(ratio);
  } else if (mode === 'translate' && t.snapGrid) {
    const snapped = snapMove(dragStart.pos, worldOf(anchor.position, worldCenter), t.space, dragStart.quat, t.gridSize);
    anchor.position.set(snapped.x - worldCenter.x, snapped.y - worldCenter.y, snapped.z - worldCenter.z);
  }
  const next = new Map<string, CellPlacedReference>();
  const newPivot = { position: worldOf(anchor.position, worldCenter), quaternion: anchor.quaternion };
  for (const [k, orig] of dragStart.members) {
    const pose = applyPivotDelta(refPose(orig), { position: dragStart.pos, quaternion: dragStart.quat }, newPivot, ratio);
    const moved = { ...orig, position: pose.position, rotation: pose.rotation, scale: pose.scale };
    next.set(k, moved);
    applyMesh(k, moved);
  }
  drag.preview = next;
  ctx.syncHighlights(next);
}

function onMouseDown({ ctx, anchor, drag }: DragSession) {
  const { controls, worldCenter, refByKey } = ctx;
  controls.enabled = false;
  drag.preview = null;
  const selected = selectedRef(ctx);
  if (!selected) { drag.start = null; return; }
  const members = new Map<string, CellPlacedReference>();
  for (const k of ctx.selectionKeys()) {
    const ref = refByKey.get(k);
    if (ref) members.set(k, ref);
  }
  members.set(selected.key, selected.ref);
  const keys = new Map<string, string>();
  for (const [k, ref] of members) keys.set(k, poseKey(refPose(ref)));
  drag.start = { members, keys, pos: worldOf(anchor.position, worldCenter), quat: anchor.quaternion.clone() };
}

function onMouseUp({ ctx, anchor, applyMesh, drag }: DragSession) {
  const { controls, worldCenter, refByKey } = ctx;
  controls.enabled = true;
  const start = drag.start;
  drag.start = null;
  const moved = drag.preview;
  drag.preview = null;
  if (!start) return;
  for (const k of start.members.keys()) {
    const orig = refByKey.get(k);
    if (orig) applyMesh(k, orig);
  }
  ctx.syncHighlights();
  const selected = selectedRef(ctx);
  if (selected) placeAnchor(anchor, selected.ref, worldCenter);
  if (!moved) return;
  ctx.commitTransforms([...moved.values()].filter(p => poseKey(refPose(p)) !== start.keys.get(p.formKey)));
}

export function attachViewportGizmo(ctx: GizmoWiringContext) {
  const { scene, camera, domElement, worldCenter, refByKey } = ctx;
  const transformControls = new TransformControls(camera, domElement);
  transformControls.size = 0.9;
  transformControls.setMode(ctx.gizmoModeRef.current);
  scene.add(transformControls.getHelper());
  const gizmoAnchor = new THREE.Object3D();
  scene.add(gizmoAnchor);

  const session: DragSession = {
    ctx, anchor: gizmoAnchor, applyMesh: createMeshMover(ctx), drag: { start: null, preview: null },
  };
  transformControls.addEventListener('objectChange', () => onObjectChange(session));
  transformControls.addEventListener('mouseDown', () => onMouseDown(session));
  transformControls.addEventListener('mouseUp', () => onMouseUp(session));

  const attachGizmoTo = (key: string | null) => {
    const r = key ? refByKey.get(key) : undefined;
    if (!r) { transformControls.detach(); return; }
    placeAnchor(gizmoAnchor, r, worldCenter);
    transformControls.attach(gizmoAnchor);
  };

  return { transformControls, attachGizmoTo };
}
