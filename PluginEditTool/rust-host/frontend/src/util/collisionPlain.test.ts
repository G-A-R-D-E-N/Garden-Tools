import { describe, expect, it } from 'vitest';
import { collisionGeoFromPlain, type PlainCollision, type PlainShape } from './collisionPlain';

const identity = [1, 0, 0, 0, 1, 0, 0, 0, 1];
const shape = (kind: number, extra: Partial<PlainShape>): PlainShape => ({
  kind, origin: [0, 0, 0], basis: identity, halfExtents: [0, 0, 0], radius: 0,
  pointA: [0, 0, 0], pointB: [0, 0, 0], points: [], indices: [], ...extra,
});
const body = (firstShape: number, shapeCount: number) => ({
  dynamic: false, origin: [0, 0, 0], basis: identity, firstShape, shapeCount, skippedShapes: 0,
});
const owner = (targetNode: number) => ({
  targetNode, node: 'Root', transform: { translation: [10, 20, 30], rotation: identity, scale: 2 },
});

describe('collisionGeoFromPlain', () => {
  it('groups shapes by body and turns engine axes back into NIF axes under the owner transform', () => {
    const raw: PlainCollision = {
      bodies: [body(0, 1), body(1, 1)],
      owners: [owner(0), owner(-1)],
      shapes: [
        shape(5, { points: [1, 2, 3, 0, 0, 0, 0, 1, 0], indices: [0, 1, 2] }),
        shape(2, { radius: 1 }),
      ],
      undecodableSystems: 1,
    };
    const geo = collisionGeoFromPlain(raw);
    expect(geo.bodies).toHaveLength(1);
    expect(geo.bodies[0].node).toBe('Root');
    expect(geo.bodies[0].shapes[0].vertices.slice(0, 3)).toEqual([12, -36, 24]);
    expect(geo.bodies[0].shapes[0].triangles).toEqual([0, 1, 2]);
    expect(geo.skipped.map(s => s.kind)).toEqual(['unlinked', 'undecodable']);
  });

  it('tessellates box, sphere, capsule and hull shapes', () => {
    const raw: PlainCollision = {
      bodies: [body(0, 4)],
      owners: [owner(0)],
      shapes: [
        shape(1, { halfExtents: [1, 1, 1] }),
        shape(2, { radius: 1 }),
        shape(3, { radius: 1, pointA: [0, 0, 0], pointB: [2, 0, 0] }),
        shape(4, { points: [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1] }),
      ],
      undecodableSystems: 0,
    };
    const shapes = collisionGeoFromPlain(raw).bodies[0].shapes;
    expect(shapes).toHaveLength(4);
    for (const s of shapes) expect(s.triangles.length % 3).toBe(0);
    expect(shapes[3].triangles).toHaveLength(12);
  });
});
