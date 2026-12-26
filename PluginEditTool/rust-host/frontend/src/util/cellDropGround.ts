import * as THREE from 'three';

export const DROP_LIFT = 16;

const _down = new THREE.Vector3(0, 0, -1);
const _origin = new THREE.Vector3();
const _corner = new THREE.Vector3();
const _pose = new THREE.Matrix4();
const _scale = new THREE.Vector3();
const _zero = new THREE.Vector3();

export function dropToGroundZ(
  pivot: THREE.Vector3,
  targets: THREE.Object3D[],
  skip: (hit: THREE.Intersection) => boolean,
  raycaster: THREE.Raycaster = new THREE.Raycaster(),
): number | null {
  _origin.set(pivot.x, pivot.y, pivot.z + DROP_LIFT);
  raycaster.set(_origin, _down);
  const hit = raycaster.intersectObjects(targets, false).find(h => !skip(h));
  return hit ? hit.point.z : null;
}

export function bottomOffsetOf(box: THREE.Box3 | undefined, quat: THREE.Quaternion, scale: number): number {
  if (!box || box.isEmpty()) return 0;
  _pose.compose(_zero, quat, _scale.setScalar(scale));
  let lowest = Infinity;
  for (let i = 0; i < 8; i++) {
    _corner.set(i & 1 ? box.max.x : box.min.x, i & 2 ? box.max.y : box.min.y, i & 4 ? box.max.z : box.min.z).applyMatrix4(_pose);
    lowest = Math.min(lowest, _corner.z);
  }
  return lowest;
}

export function dropPositionZ(hitZ: number, bottomOffset: number): number {
  return hitZ - bottomOffset;
}
