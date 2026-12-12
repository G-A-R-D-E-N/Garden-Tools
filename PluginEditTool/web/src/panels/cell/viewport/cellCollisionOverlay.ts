import * as THREE from 'three';
import type { CellPlacedReference } from '../../../core/backend';
import { placeCollisionPoints, type CollisionGeo } from '../../../util/collisionGeometry';
import { refRotation, refScale } from '../../../util/cellInstances';

const COLLISION_COLOUR = 0x3ec7ff;

export type CollisionLoader = (modelPath: string) => Promise<CollisionGeo | null>;

export interface CollisionOverlay {
  setModels: (models: ReadonlyMap<string, readonly CellPlacedReference[]>) => void;
  setVisible: (visible: boolean) => void;
  dispose: () => void;
}

export function collisionShapeGeometries(geo: CollisionGeo): THREE.BufferGeometry[] {
  const out: THREE.BufferGeometry[] = [];
  for (const body of geo.bodies) {
    for (const shape of body.shapes) {
      if (!shape.triangles.length) continue;
      const g = new THREE.BufferGeometry();
      g.setAttribute('position', new THREE.Float32BufferAttribute(
        placeCollisionPoints(shape.vertices, body.transform, body.bodyPlacement), 3));
      g.setIndex(shape.triangles);
      out.push(g);
    }
  }
  return out;
}

export function createCollisionOverlay(scene: THREE.Scene, worldCenter: THREE.Vector3, load: CollisionLoader): CollisionOverlay {
  const group = new THREE.Group();
  group.visible = false;
  scene.add(group);
  const material = new THREE.MeshBasicMaterial({
    color: COLLISION_COLOUR, wireframe: true, transparent: true, opacity: 0.6, depthWrite: false,
  });
  const requested = new Set<string>();
  const geometries: THREE.BufferGeometry[] = [];
  let models: ReadonlyMap<string, readonly CellPlacedReference[]> = new Map();
  let visible = false;
  let disposed = false;
  const dummy = new THREE.Object3D();

  const build = async (path: string) => {
    const refs = models.get(path);
    if (!refs || refs.length === 0) return;
    const geo = await load(path).catch(() => null);
    if (disposed || !geo) return;
    for (const g of collisionShapeGeometries(geo)) {
      geometries.push(g);
      const inst = new THREE.InstancedMesh(g, material, refs.length);
      refs.forEach((r, i) => {
        dummy.position.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
        refRotation(r.rotation.x, r.rotation.y, r.rotation.z, dummy.rotation);
        dummy.scale.setScalar(refScale(r.scale));
        dummy.updateMatrix();
        inst.setMatrixAt(i, dummy.matrix);
      });
      inst.instanceMatrix.needsUpdate = true;
      inst.frustumCulled = false;
      group.add(inst);
    }
  };

  const fetchMissing = () => {
    if (!visible) return;
    for (const path of models.keys()) {
      if (requested.has(path)) continue;
      requested.add(path);
      void build(path);
    }
  };

  return {
    setModels: next => { models = next; fetchMissing(); },
    setVisible: v => { visible = v; group.visible = v; fetchMissing(); },
    dispose: () => {
      disposed = true;
      group.removeFromParent();
      geometries.forEach(g => g.dispose());
      material.dispose();
    },
  };
}
