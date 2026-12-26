export const CELL_SIZE = 4096;

export type Point = [number, number];

export interface Extent {
  minX: number;
  minY: number;
  maxX: number;
  maxY: number;
}

export interface MapView {
  extent: Extent;
  scale: number;
  pad: number;
  width: number;
  height: number;
}

export const emptyExtent = (): Extent => ({ minX: Infinity, minY: Infinity, maxX: -Infinity, maxY: -Infinity });

export const growExtent = (extent: Extent, points: Point[]): Extent => {
  const next = { ...extent };
  for (const [x, y] of points) {
    if (!Number.isFinite(x) || !Number.isFinite(y)) continue;
    next.minX = Math.min(next.minX, x);
    next.minY = Math.min(next.minY, y);
    next.maxX = Math.max(next.maxX, x);
    next.maxY = Math.max(next.maxY, y);
  }
  return next;
};

export const fitView = (extent: Extent, width: number, height: number, pad = 12): MapView => {
  const usable = Number.isFinite(extent.minX) && extent.maxX > extent.minX && extent.maxY > extent.minY;
  const box = usable ? extent : { minX: 0, minY: 0, maxX: CELL_SIZE * 4, maxY: CELL_SIZE * 4 };
  const scale = Math.min((width - pad * 2) / (box.maxX - box.minX), (height - pad * 2) / (box.maxY - box.minY));
  return { extent: box, scale, pad, width, height };
};

export const toScreen = (view: MapView, x: number, y: number): Point => [
  view.pad + (x - view.extent.minX) * view.scale,
  view.pad + (view.extent.maxY - y) * view.scale,
];

export const toWorld = (view: MapView, px: number, py: number): Point => [
  view.extent.minX + (px - view.pad) / view.scale,
  view.extent.maxY - (py - view.pad) / view.scale,
];

const MAX_GRID_LINES = 80;

export const gridLines = (extent: Extent): { xs: number[]; ys: number[] } => {
  const lines = (min: number, max: number) => {
    let step = CELL_SIZE;
    while ((max - min) / step > MAX_GRID_LINES) step *= 2;
    const out: number[] = [];
    for (let at = Math.ceil(min / step) * step + 0; at <= max; at += step) out.push(at);
    return out;
  };
  return { xs: lines(extent.minX, extent.maxX), ys: lines(extent.minY, extent.maxY) };
};

const onSegment = (a: Point, b: Point, x: number, y: number) => {
  const cross = (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]);
  return cross === 0 && x >= Math.min(a[0], b[0]) && x <= Math.max(a[0], b[0])
    && y >= Math.min(a[1], b[1]) && y <= Math.max(a[1], b[1]);
};

export const pointInPolygon = (points: Point[], x: number, y: number): boolean => {
  if (points.length < 3) return false;
  let inside = false;
  for (let i = 0, j = points.length - 1; i < points.length; j = i++) {
    if (onSegment(points[j], points[i], x, y)) return true;
    if ((points[i][1] > y) !== (points[j][1] > y)
      && x < (points[j][0] - points[i][0]) * (y - points[i][1]) / (points[j][1] - points[i][1]) + points[i][0]) {
      inside = !inside;
    }
  }
  return inside;
};

export const nearestVertex = (view: MapView, points: Point[], px: number, py: number, radius: number): number | null => {
  let best: number | null = null;
  let bestDistance = radius * radius;
  points.forEach(([x, y], index) => {
    const [sx, sy] = toScreen(view, x, y);
    const distance = (sx - px) ** 2 + (sy - py) ** 2;
    if (distance <= bestDistance) {
      bestDistance = distance;
      best = index;
    }
  });
  return best;
};

export interface EdgeHit {
  after: number;
  point: Point;
}

export const nearestEdge = (view: MapView, points: Point[], px: number, py: number, radius: number): EdgeHit | null => {
  let best: EdgeHit | null = null;
  let bestDistance = radius * radius;
  for (let i = 0; i < points.length; i++) {
    const [ax, ay] = toScreen(view, ...points[i]);
    const [bx, by] = toScreen(view, ...points[(i + 1) % points.length]);
    const dx = bx - ax;
    const dy = by - ay;
    const lengthSquared = dx * dx + dy * dy;
    const t = lengthSquared === 0 ? 0 : Math.max(0, Math.min(1, ((px - ax) * dx + (py - ay) * dy) / lengthSquared));
    const distance = (ax + dx * t - px) ** 2 + (ay + dy * t - py) ** 2;
    if (distance <= bestDistance) {
      bestDistance = distance;
      best = { after: i, point: toWorld(view, ax + dx * t, ay + dy * t) };
    }
  }
  return best;
};

export const moveVertex = (points: Point[], index: number, to: Point): Point[] =>
  points.map((point, i) => (i === index ? to : point));

export const insertVertex = (points: Point[], after: number, at: Point): Point[] =>
  [...points.slice(0, after + 1), at, ...points.slice(after + 1)];

export const MIN_POINTS = 3;

export const removeVertex = (points: Point[], index: number): Point[] =>
  points.length <= MIN_POINTS ? points : points.filter((_, i) => i !== index);

export const areaProblem = (points: Point[]): string | null => {
  if (points.length < MIN_POINTS) return `An area needs at least ${MIN_POINTS} points.`;
  if (points.some(([x, y]) => !Number.isFinite(x) || !Number.isFinite(y))) return 'Every point needs finite coordinates.';
  return null;
};

export const squareAround = (center: Point, size = CELL_SIZE): Point[] => {
  const half = size / 2;
  return [
    [center[0] - half, center[1] - half],
    [center[0] + half, center[1] - half],
    [center[0] + half, center[1] + half],
    [center[0] - half, center[1] + half],
  ];
};

export const cellOf = (x: number, y: number): [number, number] => [Math.floor(x / CELL_SIZE), Math.floor(y / CELL_SIZE)];

export const colorCss = (color: [number, number, number] | null): string =>
  color ? `rgb(${color[0]}, ${color[1]}, ${color[2]})` : 'rgb(128, 128, 128)';

export const colorHex = (color: [number, number, number] | null): string =>
  '#' + (color ?? [128, 128, 128]).map(c => c.toString(16).padStart(2, '0')).join('');

export const parseColorHex = (text: string): [number, number, number] | null => {
  const match = /^#([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})$/i.exec(text.trim());
  return match ? [parseInt(match[1], 16), parseInt(match[2], 16), parseInt(match[3], 16)] : null;
};
