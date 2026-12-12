import { describe, expect, it } from 'vitest';
import * as THREE from 'three';
import type { CellPlacedReference } from '../core/backend';
import type { CellGeoMap } from '../panels/cell/viewport/cellGeometry';
import { poseQuaternion } from './cellGroupTransform';
import { settleAll, settleBody, settleReference, settleShape, type GroundProbe } from './cellSettle';

function box(sx: number, sy: number, sz: number): number[] {
  const v: number[] = [];
  for (const x of [-sx, sx]) for (const y of [-sy, sy]) for (const z of [0, sz]) v.push(x, y, z);
  return v;
}

const flat = (h: number): GroundProbe => () => h;
const up = (q: THREE.Quaternion) => new THREE.Vector3(0, 0, 1).applyQuaternion(q);
const turned = (axis: THREE.Vector3, angle: number) => new THREE.Quaternion().setFromAxisAngle(axis, angle);

function ref(over: Partial<CellPlacedReference> = {}): CellPlacedReference {
  return {
    formKey: '0A1:Fallout4.esm', editorId: 'Crate', recordType: 'REFR', baseFormKey: '0B1:Fallout4.esm',
    modelPath: 'Crate.nif', position: { x: 0, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 }, scale: 1,
    ...over,
  } as CellPlacedReference;
}

function shapeGeo(verts: number[], billboard = false) {
  return { name: 'part', verts, tris: [], normals: [], uvs: [], billboard };
}

describe('settleShape', () => {
  it('keeps the outer corners of a box and its centre', () => {
    const shape = settleShape([box(10, 10, 20)], 1)!;
    expect(shape.center.toArray()).toEqual([0, 0, 10]);
    expect(shape.points.length).toBe(8);
  });
  it('applies the reference scale', () => {
    const shape = settleShape([box(1, 1, 2)], 3)!;
    expect(shape.center.z).toBeCloseTo(3);
    expect(Math.max(...shape.points.map(p => p.x))).toBeCloseTo(3);
  });
  it('returns null with no vertices', () => {
    expect(settleShape([[]], 1)).toBeNull();
  });
});

describe('settleBody', () => {
  const crate = settleShape([box(10, 10, 20)], 1)!;

  it('drops an upright box straight onto a flat floor', () => {
    const r = settleBody(crate, new THREE.Vector3(5, 5, 100), new THREE.Quaternion(), flat(-4))!;
    expect(r.resting).toBe(true);
    expect(r.position.toArray()).toEqual([5, 5, -4]);
    expect(r.quaternion.equals(new THREE.Quaternion())).toBe(true);
  });

  // Detects: a tipped box left balanced on one edge instead of falling back onto its face.
  it('rights a tilted box onto its base', () => {
    const r = settleBody(crate, new THREE.Vector3(0, 0, 100), turned(new THREE.Vector3(1, 0, 0), 0.5), flat(0))!;
    expect(r.resting).toBe(true);
    expect(up(r.quaternion).z).toBeGreaterThan(0.999);
    expect(Math.abs(r.position.z)).toBeLessThan(0.2);
  });

  it('lays a leaning tall post on its side', () => {
    const post = settleShape([box(2, 2, 40)], 1)!;
    const r = settleBody(post, new THREE.Vector3(0, 0, 100), turned(new THREE.Vector3(0, 1, 0), 0.3), flat(0))!;
    expect(r.resting).toBe(true);
    expect(Math.abs(up(r.quaternion).z)).toBeLessThan(0.01);
    expect(r.position.z).toBeCloseTo(2, 1);
  });

  it('tilts a box to match a slope', () => {
    const slope: GroundProbe = x => 0.2 * x;
    const r = settleBody(crate, new THREE.Vector3(0, 0, 100), new THREE.Quaternion(), slope)!;
    expect(r.resting).toBe(true);
    const normal = new THREE.Vector3(-0.2, 0, 1).normalize();
    expect(up(r.quaternion).dot(normal)).toBeGreaterThan(0.999);
  });

  it('gives up when nothing is below', () => {
    expect(settleBody(crate, new THREE.Vector3(0, 0, 10), new THREE.Quaternion(), () => null)).toBeNull();
  });
});

describe('settleReference', () => {
  const origin = new THREE.Vector3(1000, 2000, 0);
  const geometry: CellGeoMap = {
    'Crate.nif': { fo4: true, shapes: [shapeGeo(box(10, 10, 20)), shapeGeo(box(500, 500, 500), true)] },
    'Broken.nif': { error: 'missing' },
  };

  it('moves a floating reference down in plugin coordinates and ignores billboards', () => {
    const out = settleReference(ref({ position: { x: 1010, y: 2020, z: 300 } }), geometry, origin, flat(50));
    expect(out.kind).toBe('moved');
    if (out.kind !== 'moved') return;
    expect(out.resting).toBe(true);
    expect(out.ref.position).toEqual({ x: 1010, y: 2020, z: 50 });
    expect(out.ref.rotation.x).toBeCloseTo(0);
    expect(out.ref.formKey).toBe('0A1:Fallout4.esm');
  });

  it('reports a reference that already rests as still', () => {
    expect(settleReference(ref({ position: { x: 1000, y: 2000, z: 50 } }), geometry, origin, flat(50)).kind).toBe('still');
  });

  it('turns a tipped reference upright', () => {
    const out = settleReference(ref({ position: { x: 1000, y: 2000, z: 80 }, rotation: { x: 0.4, y: 0, z: 0 } }), geometry, origin, flat(0));
    expect(out.kind).toBe('moved');
    if (out.kind !== 'moved') return;
    expect(up(poseQuaternion(out.ref.rotation)).z).toBeGreaterThan(0.999);
  });

  it('skips references with no usable model', () => {
    expect(settleReference(ref({ modelPath: null }), geometry, origin, flat(0)).kind).toBe('noShape');
    expect(settleReference(ref({ modelPath: 'Broken.nif' }), geometry, origin, flat(0)).kind).toBe('noShape');
    expect(settleReference(ref({ modelPath: 'Unloaded.nif' }), geometry, origin, flat(0)).kind).toBe('noShape');
  });

  it('reports nothing below', () => {
    expect(settleReference(ref(), geometry, origin, () => null).kind).toBe('nothingBelow');
  });

  it('settles a batch, logs what it skipped and says how to undo', () => {
    const lines: string[] = [];
    const moved = settleAll(
      [ref({ position: { x: 1000, y: 2000, z: 90 } }), ref({ formKey: '0A2:Fallout4.esm', editorId: 'Ghost', modelPath: null }), undefined],
      geometry, origin, flat(0), line => lines.push(line),
    );
    expect(moved.map(r => r.position.z)).toEqual([0]);
    expect(lines).toEqual(['x settle: no model to settle for Ghost', 'settled 1 of 3; Ctrl+Z puts them back']);
  });
});
