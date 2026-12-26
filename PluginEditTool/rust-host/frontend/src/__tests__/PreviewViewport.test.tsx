import * as THREE from 'three';
import { describe, expect, it } from 'vitest';
import type { CellPlacedReference } from '../core/backend';
import { targetCentroid } from '../panels/cell/viewport/cellViewportSelection';

const ref = (formKey: string, x: number, y: number, z: number): CellPlacedReference => ({
  formKey, recordType: 'REFR', baseFormKey: '000001:Mod.esp', modelPath: null,
  position: { x, y, z }, rotation: { x: 0, y: 0, z: 0 }, scale: 1,
});

describe('cell viewport selection centroid', () => {
  it('averages selected references in world-centred scene coordinates', () => {
    const refs = new Map([
      ['a', ref('a', 12, 24, 36)],
      ['b', ref('b', 18, 26, 42)],
    ]);
    const centroid = targetCentroid(['a', 'b'], refs, new THREE.Vector3(10, 20, 30));
    expect(centroid.x).toBeCloseTo(5);
    expect(centroid.y).toBeCloseTo(5);
    expect(centroid.z).toBeCloseTo(9);
  });

  it('returns the origin for an empty selection and ignores unknown keys', () => {
    const refs = new Map([['a', ref('a', 12, 24, 36)]]);
    const origin = targetCentroid([], refs, new THREE.Vector3(10, 20, 30));
    expect(origin.toArray()).toEqual([0, 0, 0]);
    const partial = targetCentroid(['missing', 'a'], refs, new THREE.Vector3(10, 20, 30));
    expect(partial.x).toBeCloseTo(1);
    expect(partial.y).toBeCloseTo(2);
    expect(partial.z).toBeCloseTo(3);
  });
});
