import * as THREE from 'three';
import type { CellPlacedReference } from '../core/backend';
import type { CellGeoMap } from '../panels/cell/viewport/cellGeometry';
import { refScale } from './cellInstances';
import { poseQuaternion, quaternionToRotation } from './cellGroupTransform';

export const SETTLE_CONTACT = 0.1;
export const SETTLE_MAX_STEPS = 400;
const START_STEP = THREE.MathUtils.degToRad(6);
const MIN_STEP = THREE.MathUtils.degToRad(0.05);
const DIRECTIONS = 64;

export interface SettleShape {
  points: THREE.Vector3[];
  center: THREE.Vector3;
}

export type GroundProbe = (x: number, y: number, fromZ: number) => number | null;

export interface SettleResult {
  position: THREE.Vector3;
  quaternion: THREE.Quaternion;
  resting: boolean;
  steps: number;
}

// Invariant: the points are the vertices that lie furthest out along a fixed spread of directions, so they trace the convex hull the object can rest on.
export function settleShape(vertexLists: ArrayLike<number>[], scale: number): SettleShape | null {
  const box = new THREE.Box3();
  const all: THREE.Vector3[] = [];
  for (const list of vertexLists) {
    for (let i = 0; i + 2 < list.length; i += 3) {
      const v = new THREE.Vector3(list[i], list[i + 1], list[i + 2]).multiplyScalar(scale);
      all.push(v);
      box.expandByPoint(v);
    }
  }
  if (all.length === 0) return null;
  const picked = new Set<THREE.Vector3>();
  const dir = new THREE.Vector3();
  const golden = Math.PI * (3 - Math.sqrt(5));
  for (let d = 0; d < DIRECTIONS; d++) {
    const z = 1 - (2 * d + 1) / DIRECTIONS;
    const r = Math.sqrt(1 - z * z);
    dir.set(Math.cos(golden * d) * r, Math.sin(golden * d) * r, z);
    let best = all[0];
    let bestDot = -Infinity;
    for (const v of all) {
      const dot = v.dot(dir);
      if (dot > bestDot) { bestDot = dot; best = v; }
    }
    picked.add(best);
  }
  return { points: [...picked], center: box.getCenter(new THREE.Vector3()) };
}

type Flat = { x: number; y: number };

function hull2d(points: Flat[]): Flat[] {
  const sorted = [...points].sort((a, b) => a.x - b.x || a.y - b.y);
  if (sorted.length < 3) return sorted;
  const cross = (o: Flat, a: Flat, b: Flat) => (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
  const lower: Flat[] = [];
  for (const p of sorted) {
    while (lower.length >= 2 && cross(lower[lower.length - 2], lower[lower.length - 1], p) <= 1e-9) lower.pop();
    lower.push(p);
  }
  const upper: Flat[] = [];
  for (const p of [...sorted].reverse()) {
    while (upper.length >= 2 && cross(upper[upper.length - 2], upper[upper.length - 1], p) <= 1e-9) upper.pop();
    upper.push(p);
  }
  return [...lower.slice(0, -1), ...upper.slice(0, -1)];
}

function closestOnSegment(p: Flat, a: Flat, b: Flat): Flat {
  const dx = b.x - a.x;
  const dy = b.y - a.y;
  const len = dx * dx + dy * dy;
  const t = len === 0 ? 0 : Math.min(1, Math.max(0, ((p.x - a.x) * dx + (p.y - a.y) * dy) / len));
  return { x: a.x + dx * t, y: a.y + dy * t };
}

// Requires: hull is counter-clockwise with at least three corners.
function insideHull(p: Flat, hull: Flat[]): boolean {
  for (let i = 0; i < hull.length; i++) {
    const a = hull[i];
    const b = hull[(i + 1) % hull.length];
    if ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) < -1e-6) return false;
  }
  return true;
}

function nearestSupport(p: Flat, hull: Flat[]): Flat {
  if (hull.length === 1) return hull[0];
  let best = hull[0];
  let bestDistance = Infinity;
  const edges = hull.length === 2 ? 1 : hull.length;
  for (let i = 0; i < edges; i++) {
    const q = closestOnSegment(p, hull[i], hull[(i + 1) % hull.length]);
    const distance = Math.hypot(p.x - q.x, p.y - q.y);
    if (distance < bestDistance) { bestDistance = distance; best = q; }
  }
  return best;
}

// Constraint: a quasi-static settle with no velocity, bounce, slide or push: the object falls until it touches, then tips about its contacts until its centre sits over them.
export function settleBody(shape: SettleShape, start: THREE.Vector3, rotation: THREE.Quaternion, ground: GroundProbe): SettleResult | null {
  const position = start.clone();
  const quaternion = rotation.clone();
  const world = shape.points.map(() => new THREE.Vector3());
  const center = new THREE.Vector3();
  const axis = new THREE.Vector3();
  const turn = new THREE.Quaternion();
  const pivot = new THREE.Vector3();
  let step = START_STEP;
  let lastLean: Flat | null = null;
  for (let steps = 1; steps <= SETTLE_MAX_STEPS; steps++) {
    let top = -Infinity;
    shape.points.forEach((p, i) => { world[i].copy(p).applyQuaternion(quaternion).add(position); top = Math.max(top, world[i].z); });
    const fromZ = top + 16;
    const gaps = world.map(w => { const hit = ground(w.x, w.y, fromZ); return hit === null ? Infinity : w.z - hit; });
    const drop = Math.min(...gaps);
    if (!Number.isFinite(drop)) return null;
    position.z -= drop;
    const touching = world.filter((_, i) => gaps[i] - drop < SETTLE_CONTACT);
    const contacts = touching.map(w => ({ x: w.x, y: w.y }));
    center.copy(shape.center).applyQuaternion(quaternion).add(position);
    const hull = hull2d(contacts);
    const flatCenter = { x: center.x, y: center.y };
    if (hull.length >= 3 && insideHull(flatCenter, hull)) return { position, quaternion, resting: true, steps };
    const support = nearestSupport(flatCenter, hull);
    const lean = { x: center.x - support.x, y: center.y - support.y };
    const reach = Math.hypot(lean.x, lean.y);
    if (reach < 1e-4) return { position, quaternion, resting: true, steps };
    if (lastLean && lastLean.x * lean.x + lastLean.y * lean.y < 0) step /= 2;
    if (step < MIN_STEP) return { position, quaternion, resting: true, steps };
    lastLean = lean;
    axis.set(-lean.y / reach, lean.x / reach, 0);
    turn.setFromAxisAngle(axis, step);
    pivot.set(support.x, support.y, touching.reduce((sum, w) => sum + w.z, 0) / touching.length - drop);
    position.sub(pivot).applyQuaternion(turn).add(pivot);
    quaternion.premultiply(turn);
  }
  return { position, quaternion, resting: false, steps: SETTLE_MAX_STEPS };
}

export type SettleOutcome =
  | { kind: 'moved'; ref: CellPlacedReference; resting: boolean }
  | { kind: 'still' }
  | { kind: 'noShape' }
  | { kind: 'nothingBelow' };

export const SETTLE_SKIPPED: Record<'noShape' | 'nothingBelow', string> = { noShape: 'no model to settle for', nothingBelow: 'nothing below' };

// Requires: worldCenter is the scene origin the viewport subtracts from every reference position.
export function settleReference(r: CellPlacedReference, geometry: CellGeoMap, worldCenter: THREE.Vector3, ground: GroundProbe): SettleOutcome {
  const geo = r.modelPath ? geometry[r.modelPath] : undefined;
  if (!geo || 'error' in geo) return { kind: 'noShape' };
  const shape = settleShape(geo.shapes.filter(part => !part.billboard).map(part => part.verts), refScale(r.scale));
  if (!shape) return { kind: 'noShape' };
  const start = new THREE.Vector3(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
  const result = settleBody(shape, start, poseQuaternion(r.rotation), ground);
  if (!result) return { kind: 'nothingBelow' };
  if (result.position.distanceTo(start) < 1e-3 && Math.abs(result.quaternion.dot(poseQuaternion(r.rotation))) > 1 - 1e-9) return { kind: 'still' };
  const position = { x: result.position.x + worldCenter.x, y: result.position.y + worldCenter.y, z: result.position.z + worldCenter.z };
  return { kind: 'moved', ref: { ...r, position, rotation: quaternionToRotation(result.quaternion) }, resting: result.resting };
}

export function settleAll(
  refs: readonly (CellPlacedReference | undefined)[], geometry: CellGeoMap, worldCenter: THREE.Vector3, ground: GroundProbe, log?: (line: string) => void,
): CellPlacedReference[] {
  const moved: CellPlacedReference[] = [];
  for (const r of refs) {
    const out = r ? settleReference(r, geometry, worldCenter, ground) : null;
    if (out?.kind === 'moved') moved.push(out.ref);
    else if (r && out && out.kind !== 'still') log?.(`x settle: ${SETTLE_SKIPPED[out.kind]} ${r.editorId || r.formKey}`);
  }
  if (moved.length > 0) log?.(`settled ${moved.length} of ${refs.length}; Ctrl+Z puts them back`);
  return moved;
}
