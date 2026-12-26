import type { Point } from './clothClient';

export interface Camera {
  yaw: number;
  pitch: number;
  center: Point;
  scale: number;
  width: number;
  height: number;
}

export function fitCamera(points: Point[], width: number, height: number, yaw: number, pitch: number): Camera {
  const min: Point = [Infinity, Infinity, Infinity];
  const max: Point = [-Infinity, -Infinity, -Infinity];
  for (const p of points) {
    for (let i = 0; i < 3; i += 1) {
      min[i] = Math.min(min[i], p[i]);
      max[i] = Math.max(max[i], p[i]);
    }
  }
  if (!points.length) return { yaw, pitch, center: [0, 0, 0], scale: 1, width, height };
  const center: Point = [(min[0] + max[0]) / 2, (min[1] + max[1]) / 2, (min[2] + max[2]) / 2];
  const cy = Math.cos(yaw);
  const sy = Math.sin(yaw);
  const cp = Math.cos(pitch);
  const sp = Math.sin(pitch);
  let maxSide = 0;
  let maxUp = 0;
  for (const p of points) {
    const x = p[0] - center[0];
    const y = p[1] - center[1];
    const z = p[2] - center[2];
    const side = Math.abs(x * cy - y * sy);
    const forward = x * sy + y * cy;
    const up = Math.abs(z * cp - forward * sp);
    if (side > maxSide) maxSide = side;
    if (up > maxUp) maxUp = up;
  }
  const scaleX = maxSide > 0 ? (width * 0.85) / (2 * maxSide) : Infinity;
  const scaleY = maxUp > 0 ? (height * 0.85) / (2 * maxUp) : Infinity;
  const scale = Number.isFinite(Math.min(scaleX, scaleY)) ? Math.min(scaleX, scaleY) : 1;
  return { yaw, pitch, center, scale, width, height };
}

/** Screen x, screen y and depth; Z is up and larger depth is further away. */
export function project(p: Point, camera: Camera): Point {
  const x = p[0] - camera.center[0];
  const y = p[1] - camera.center[1];
  const z = p[2] - camera.center[2];
  const cy = Math.cos(camera.yaw);
  const sy = Math.sin(camera.yaw);
  const side = x * cy - y * sy;
  const forward = x * sy + y * cy;
  const cp = Math.cos(camera.pitch);
  const sp = Math.sin(camera.pitch);
  const up = z * cp - forward * sp;
  const depth = z * sp + forward * cp;
  return [camera.width / 2 + side * camera.scale, camera.height / 2 - up * camera.scale, depth];
}

export function pickWithin(screen: Point[], x: number, y: number, radius: number): number[] {
  return screen.flatMap((p, index) => Math.hypot(p[0] - x, p[1] - y) <= radius ? [index] : []);
}

export const framePoints = (flat: number[]): Point[] =>
  Array.from({ length: Math.floor(flat.length / 3) }, (_, i) => [flat[3 * i], flat[3 * i + 1], flat[3 * i + 2]]);
