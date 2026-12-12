export interface Point2 { x: number; y: number }
export interface Ray { origin: [number, number, number]; dir: [number, number, number] }

export const nearestPoint = (points: readonly (Point2 | null)[], at: Point2, radius: number): number | null => {
  let best: number | null = null;
  let bestD = radius;
  points.forEach((p, i) => {
    if (!p) return;
    const d = Math.hypot(p.x - at.x, p.y - at.y);
    if (d <= bestD) { bestD = d; best = i; }
  });
  return best;
};

const segmentDistance = (a: Point2, b: Point2, p: Point2): number => {
  const dx = b.x - a.x;
  const dy = b.y - a.y;
  const len2 = dx * dx + dy * dy;
  const t = len2 === 0 ? 0 : Math.max(0, Math.min(1, ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2));
  return Math.hypot(a.x + t * dx - p.x, a.y + t * dy - p.y);
};

export const nearestSegment = (
  segments: readonly ([Point2, Point2] | null)[], at: Point2, radius: number,
): number | null => {
  let best: number | null = null;
  let bestD = radius;
  segments.forEach((s, i) => {
    if (!s) return;
    const d = segmentDistance(s[0], s[1], at);
    if (d <= bestD) { bestD = d; best = i; }
  });
  return best;
};

const sub = (a: number[], b: number[]) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const cross = (a: number[], b: number[]) => [
  a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const dot = (a: number[], b: number[]) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];

export const rayTriangle = (
  ray: Ray, a: number[], b: number[], c: number[],
): number | null => {
  const e1 = sub(b, a);
  const e2 = sub(c, a);
  const h = cross(ray.dir, e2);
  const det = dot(e1, h);
  if (Math.abs(det) < 1e-9) return null;
  const f = 1 / det;
  const s = sub(ray.origin, a);
  const u = f * dot(s, h);
  if (u < 0 || u > 1) return null;
  const q = cross(s, e1);
  const v = f * dot(ray.dir, q);
  if (v < 0 || u + v > 1) return null;
  const t = f * dot(e2, q);
  return t > 0 ? t : null;
};

export const nearestTriangle = (
  triangles: readonly ([number[], number[], number[]] | null)[], ray: Ray,
): number | null => {
  let best: number | null = null;
  let bestT = Infinity;
  triangles.forEach((tri, i) => {
    if (!tri) return;
    const t = rayTriangle(ray, tri[0], tri[1], tri[2]);
    if (t !== null && t < bestT) { bestT = t; best = i; }
  });
  return best;
};

export const rayPlaneZ = (ray: Ray, z: number): [number, number, number] | null => {
  if (Math.abs(ray.dir[2]) < 1e-9) return null;
  const t = (z - ray.origin[2]) / ray.dir[2];
  if (t <= 0) return null;
  return [ray.origin[0] + ray.dir[0] * t, ray.origin[1] + ray.dir[1] * t, z];
};
