import * as THREE from 'three';
import type { HkxBone } from '../../core/backend';
import { ragdollGeometry, type RagdollScene } from './skeleton/hkxRagdollScene';
import type { Vec3 } from '../../util/hkxViewOptions';
import { arrowSegments, motionArm, pathLine, tickSegment, type MotionShape } from '../../util/rootMotionView';

function segmentPoints(bones: HkxBone[]): THREE.Vector3[] {
  const points: THREE.Vector3[] = [];
  for (const bone of bones) {
    const parent = bones[bone.parent];
    if (!parent) continue;
    points.push(new THREE.Vector3(...parent.translation), new THREE.Vector3(...bone.translation));
  }
  return points;
}

function addSegments(points: Vec3[], segments: [Vec3, Vec3][]): void {
  for (const [from, to] of segments) points.push(from, to);
}

function overlayPoints(shape: MotionShape, extent: number): Vec3[] {
  const points: Vec3[] = [];
  const line = pathLine(shape.path);
  for (let i = 1; i < line.length; i++) points.push(line[i - 1], line[i]);
  const arm = motionArm(extent);
  addSegments(points, shape.marks.map(mark => tickSegment(mark, arm)));
  const end = shape.path[shape.path.length - 1];
  if (end) addSegments(points, arrowSegments(end, shape.forward, arm));
  return points;
}

const lineSet = (points: THREE.Vector3[], material: THREE.Material) =>
  new THREE.LineSegments(new THREE.BufferGeometry().setFromPoints(points), material);

function drop(scene: THREE.Scene, set: THREE.LineSegments | null): null {
  if (set) {
    scene.remove(set);
    set.geometry.dispose();
  }
  return null;
}

export function createSkeletonLayer(scene: THREE.Scene) {
  const material = new THREE.LineBasicMaterial({ color: 0x9ad4ff });
  const ragdollMaterial = new THREE.LineBasicMaterial({ color: 0xf0b26a });
  const selectedMaterial = new THREE.LineBasicMaterial({ color: 0xff4fa0 });
  const referenceMaterial = new THREE.LineBasicMaterial({ color: 0x8a909c, transparent: true, opacity: 0.5 });
  let lines: THREE.LineSegments | null = null;
  let referenceLines: THREE.LineSegments | null = null;
  let ragdollLines: THREE.LineSegments[] = [];
  let visible = true;

  const clearRagdoll = () => {
    for (const set of ragdollLines) drop(scene, set);
    ragdollLines = [];
  };

  return {
    lines: () => lines,
    setBones(bones: HkxBone[] | null) {
      lines = drop(scene, lines);
      if (!bones || bones.length === 0) return;
      lines = lineSet(segmentPoints(bones), material);
      lines.visible = visible;
      scene.add(lines);
    },
    setReference(bones: HkxBone[] | null) {
      referenceLines = drop(scene, referenceLines);
      if (!bones || bones.length === 0) return;
      referenceLines = lineSet(segmentPoints(bones), referenceMaterial);
      scene.add(referenceLines);
    },
    setRagdoll(ragdoll: RagdollScene | null) {
      clearRagdoll();
      visible = ragdoll ? ragdoll.overlays.skeleton : true;
      if (lines) lines.visible = visible;
      if (!ragdoll) return;
      const geometry = ragdollGeometry(ragdoll);
      for (const [points, mat] of [[geometry.normal, ragdollMaterial], [geometry.selected, selectedMaterial]] as const) {
        if (points.length === 0) continue;
        const set = lineSet(points.map(p => new THREE.Vector3(...p)), mat);
        scene.add(set);
        ragdollLines.push(set);
      }
    },
    dispose() {
      lines?.geometry.dispose();
      referenceLines?.geometry.dispose();
      clearRagdoll();
      material.dispose();
      referenceMaterial.dispose();
      ragdollMaterial.dispose();
      selectedMaterial.dispose();
    },
  };
}

export function createOverlayLayer(scene: THREE.Scene) {
  const material = new THREE.LineBasicMaterial({ color: 0xdaa520 });
  let lines: THREE.LineSegments | null = null;
  let shape: MotionShape | null = null;
  let visible = true;
  let hadBox = false;

  return {
    shape: () => shape,
    hadBox: () => hadBox,
    rebuild(next: MotionShape | null, boneBox: THREE.Box3 | null) {
      lines = drop(scene, lines);
      shape = next;
      hadBox = boneBox !== null;
      if (!next) return;
      const bounds = new THREE.Box3().setFromPoints(pathLine(next.path).map(point => new THREE.Vector3(...point)));
      if (boneBox) bounds.union(boneBox);
      const size = bounds.getSize(new THREE.Vector3());
      const points = overlayPoints(next, Math.max(size.x, size.y, size.z));
      lines = lineSet(points.map(point => new THREE.Vector3(...point)), material);
      lines.visible = visible;
      scene.add(lines);
    },
    setVisible(next: boolean) {
      visible = next;
      if (lines) lines.visible = next;
    },
    dispose() {
      lines?.geometry.dispose();
      material.dispose();
    },
  };
}
