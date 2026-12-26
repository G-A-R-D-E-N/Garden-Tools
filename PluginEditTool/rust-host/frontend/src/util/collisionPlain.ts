import * as THREE from 'three';
import { ConvexGeometry } from 'three/addons/geometries/ConvexGeometry.js';
import type { CollisionBodyGeo, CollisionGeo, CollisionShapeGeo, NifTransform } from './collisionGeometry';

/** The host's plain collision reply: engine axes (NIF x, y, z become x, z, -y) in metres, matrices row-major. */
export interface PlainShape {
  kind: number; origin: number[]; basis: number[]; halfExtents: number[]; radius: number;
  pointA: number[]; pointB: number[]; points: number[]; indices: number[];
}
export interface PlainCollision {
  bodies: { dynamic: boolean; origin: number[]; basis: number[]; firstShape: number; shapeCount: number; skippedShapes: number }[];
  owners: { targetNode: number; node: string; transform: { translation: number[]; rotation: number[]; scale: number } }[];
  shapes: PlainShape[];
  undecodableSystems: number;
}

const BOX = 1;
const SPHERE = 2;
const CAPSULE = 3;
const HULL = 4;
const MESH = 5;

const IDENTITY: NifTransform = { t: [0, 0, 0], r: [1, 0, 0, 0, 1, 0, 0, 0, 1], s: 1 };
const TO_NIF_AXES = new THREE.Matrix4().set(1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1);

function matrix(r: number[], t: number[], s = 1): THREE.Matrix4 {
  return new THREE.Matrix4().set(
    r[0] * s, r[1] * s, r[2] * s, t[0],
    r[3] * s, r[4] * s, r[5] * s, t[1],
    r[6] * s, r[7] * s, r[8] * s, t[2],
    0, 0, 0, 1,
  );
}

function capsule(shape: PlainShape): THREE.BufferGeometry {
  const start = new THREE.Vector3().fromArray(shape.pointA);
  const axis = new THREE.Vector3().fromArray(shape.pointB).sub(start);
  const turn = new THREE.Quaternion().setFromUnitVectors(new THREE.Vector3(0, 1, 0), axis.clone().normalize());
  const middle = start.addScaledVector(axis, 0.5);
  return new THREE.CapsuleGeometry(shape.radius, axis.length(), 4, 12)
    .applyQuaternion(turn)
    .translate(middle.x, middle.y, middle.z);
}

function geometry(shape: PlainShape): THREE.BufferGeometry | null {
  const [x, y, z] = shape.origin;
  if (shape.kind === BOX) {
    const [hx, hy, hz] = shape.halfExtents;
    return new THREE.BoxGeometry(2 * hx, 2 * hy, 2 * hz).applyMatrix4(matrix(shape.basis, shape.origin));
  }
  if (shape.kind === SPHERE) return new THREE.SphereGeometry(shape.radius, 12, 8).translate(x, y, z);
  if (shape.kind === CAPSULE) return capsule(shape);
  if (shape.kind === HULL) {
    const points: THREE.Vector3[] = [];
    for (let i = 0; i < shape.points.length; i += 3) points.push(new THREE.Vector3().fromArray(shape.points, i));
    return new ConvexGeometry(points);
  }
  if (shape.kind !== MESH) return null;
  const mesh = new THREE.BufferGeometry();
  mesh.setAttribute('position', new THREE.Float32BufferAttribute(shape.points, 3));
  mesh.setIndex(shape.indices);
  return mesh;
}

function placed(shape: PlainShape, place: THREE.Matrix4): CollisionShapeGeo[] {
  const built = geometry(shape);
  if (!built) return [];
  built.applyMatrix4(place);
  const vertices = Array.from(built.getAttribute('position').array);
  const triangles = built.index ? Array.from(built.index.array) : Array.from({ length: vertices.length / 3 }, (_, i) => i);
  built.dispose();
  return triangles.length ? [{ vertices, triangles }] : [];
}

/** Tessellates the plain reply into world-placed triangles in NIF axes, still in Havok metres. */
export function collisionGeoFromPlain(raw: PlainCollision): CollisionGeo {
  const bodies: CollisionBodyGeo[] = [];
  const skipped: CollisionGeo['skipped'] = [];
  raw.bodies.forEach((body, i) => {
    const owner = raw.owners[i];
    if (!owner || owner.targetNode < 0) {
      skipped.push({ node: '', kind: 'unlinked' });
      return;
    }
    const { translation, rotation, scale } = owner.transform;
    const place = TO_NIF_AXES.clone().multiply(matrix(rotation, translation, scale)).multiply(matrix(body.basis, body.origin));
    const shapes = raw.shapes.slice(body.firstShape, body.firstShape + body.shapeCount).flatMap(s => placed(s, place));
    if (body.skippedShapes > 0 || shapes.length < body.shapeCount) skipped.push({ node: owner.node, kind: 'unsupported' });
    bodies.push({ node: owner.node, motion: body.dynamic ? 'dynamic' : 'static', transform: IDENTITY, shapes });
  });
  for (let i = 0; i < raw.undecodableSystems; i++) skipped.push({ node: '', kind: 'undecodable' });
  return { bodies, skipped };
}
