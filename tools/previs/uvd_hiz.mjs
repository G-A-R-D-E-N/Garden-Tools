// Constraint: mirrors Radicle/src/previs/uvd_hiz.cpp step for step, so the JS and C++ builders cull the same objects; inputs are rounded to float32 as the C++ arrays hold them.
const f32 = Math.fround;

export const FACE_SIZE = 64;
export const NEAR = 1.0;
export const DEPTH_MARGIN = 0.5;
export const VIEW_STEP = f32(256);
export const VIEW_MARGIN = f32(256);
export const MAX_EYES_PER_AXIS = [12, 12, 6];

const SIZE = FACE_SIZE;
const INF = Infinity;
const EDGE_SLACK = 1e-7;
const MIN_AREA = 1e-18;
const PARALLEL = 1e-12;
const ZOOM_SIZE = 16;
const ZOOM_PIXELS = 16.0;
const ZOOM_PAD = 0.625;
const ZOOM_MIN_HALF = 1.0 / FACE_SIZE;
const ZOOM_WINDOW = [0, ZOOM_SIZE - 1, 0, ZOOM_SIZE - 1];
const FRUSTUM = [[0, 0, 1, NEAR], [-1, 0, 1, 0], [1, 0, 1, 0], [0, -1, 1, 0], [0, 1, 1, 0]];
const KEEP_MARGIN = 6.0 / FACE_SIZE;
const KEEP = [[0, 0, 1, NEAR], [-1, 0, 1 + KEEP_MARGIN, 0], [1, 0, 1 + KEEP_MARGIN, 0], [0, -1, 1 + KEEP_MARGIN, 0], [0, 1, 1 + KEEP_MARGIN, 0]];
const SIDES = [[0, 1, 3, 2], [4, 5, 7, 6], [0, 1, 5, 4], [2, 3, 7, 6], [0, 2, 6, 4], [1, 3, 7, 5]];
const BINS = 16;
const BIN_PIXELS = SIZE / BINS;
const SCOPE_PIXELS = 2;
const FAR_SLACK = 1.0;
const CLUSTER = 32;

function faceOf(index) {
  const axis = Math.floor(index / 2);
  return { forward: axis, right: (axis + 1) % 3, up: (axis + 2) % 3, sign: index % 2 === 0 ? 1.0 : -1.0, centreU: 0.0, centreV: 0.0, scale: 1.0 };
}

function toFace(face, p, eye) {
  const depth = face.sign * (p[face.forward] - eye[face.forward]);
  return [(p[face.right] - eye[face.right] - face.centreU * depth) / face.scale, (p[face.up] - eye[face.up] - face.centreV * depth) / face.scale, depth];
}

const distanceTo = (plane, p) => plane[0] * p[0] + plane[1] * p[1] + plane[2] * p[2] - plane[3];

function clip(poly, plane) {
  const out = [];
  for (let i = 0; i < poly.length; i++) {
    const a = poly[i], b = poly[(i + 1) % poly.length];
    const da = distanceTo(plane, a), db = distanceTo(plane, b);
    if (da >= 0.0) out.push(a);
    if ((da >= 0.0) !== (db >= 0.0)) {
      const t = da / (da - db);
      out.push([a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t]);
    }
  }
  return out;
}

const finite3 = p => Number.isFinite(p[0]) && Number.isFinite(p[1]) && Number.isFinite(p[2]);
const clamp = (v, lo, hi) => (v < lo ? lo : hi < v ? hi : v);

function raster(depth, side, window, a, b, c) {
  const sx = [a[0] / a[2], b[0] / b[2], c[0] / c[2]];
  const sy = [a[1] / a[2], b[1] / b[2], c[1] / c[2]];
  const area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
  if (!(Math.abs(area) > MIN_AREA)) return;
  const e1 = [b[0] - a[0], b[1] - a[1], b[2] - a[2]];
  const e2 = [c[0] - a[0], c[1] - a[1], c[2] - a[2]];
  const n = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]];
  const length = Math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  const plane = n[0] * a[0] + n[1] * a[1] + n[2] * a[2];
  const pixelRange = (s, upper) => {
    const at = ((upper ? Math.max(...s) : Math.min(...s)) + 1.0) * 0.5 * side - 0.5;
    return Math.trunc(clamp(upper ? Math.ceil(at) : Math.floor(at), 0.0, side - 1.0));
  };
  const x0 = Math.max(pixelRange(sx, false), window[0]), x1 = Math.min(pixelRange(sx, true), window[1]);
  const y0 = Math.max(pixelRange(sy, false), window[2]), y1 = Math.min(pixelRange(sy, true), window[3]);
  for (let y = y0; y <= y1; y++) {
    const py = (y + 0.5) * 2.0 / side - 1.0;
    for (let x = x0; x <= x1; x++) {
      const px = (x + 0.5) * 2.0 / side - 1.0;
      const l0 = ((sx[1] - px) * (sy[2] - py) - (sy[1] - py) * (sx[2] - px)) / area;
      const l1 = ((sx[2] - px) * (sy[0] - py) - (sy[2] - py) * (sx[0] - px)) / area;
      const l2 = ((sx[0] - px) * (sy[1] - py) - (sy[0] - py) * (sx[1] - px)) / area;
      if (l0 < -EDGE_SLACK || l1 < -EDGE_SLACK || l2 < -EDGE_SLACK) continue;
      const along = n[0] * px + n[1] * py + n[2];
      if (!(Math.abs(along) > PARALLEL * length)) continue;
      const t = plane / along;
      if (!(t > 0.0) || !Number.isFinite(t)) continue;
      if (t < depth[y * side + x]) depth[y * side + x] = t;
    }
  }
}

// Constraint: a texel keeps the largest depth of itself and its eight neighbours, and a texel outside the mask holds minus infinity.
function buildPyramid(depth, side, mask = null) {
  const base = new Float64Array(side * side).fill(-INF);
  for (let y = 0; y < side; y++) {
    for (let x = 0; x < side; x++) {
      if (mask && mask[y * side + x] === 0) continue;
      let worst = -INF;
      for (let yy = Math.max(y - 1, 0); yy <= Math.min(y + 1, side - 1); yy++) {
        for (let xx = Math.max(x - 1, 0); xx <= Math.min(x + 1, side - 1); xx++) worst = Math.max(worst, depth[yy * side + xx]);
      }
      base[y * side + x] = worst;
    }
  }
  const levels = [base];
  for (let size = side >> 1; size >= 1; size >>= 1) {
    const below = levels[levels.length - 1];
    const next = new Float64Array(size * size);
    for (let y = 0; y < size; y++) {
      for (let x = 0; x < size; x++) {
        next[y * size + x] = Math.max(below[2 * y * 2 * size + 2 * x], below[2 * y * 2 * size + 2 * x + 1],
          below[(2 * y + 1) * 2 * size + 2 * x], below[(2 * y + 1) * 2 * size + 2 * x + 1]);
      }
    }
    levels.push(next);
  }
  return levels;
}

const corner = (box, i) => [i & 1 ? box.hi[0] : box.lo[0], i & 2 ? box.hi[1] : box.lo[1], i & 4 ? box.hi[2] : box.lo[2]];
const inside = (box, eye) => [0, 1, 2].every(a => !(eye[a] < box.lo[a] || eye[a] > box.hi[a]));

function nearestInTexel(sides, width, level, tx, ty) {
  const scale = 2.0 * (1 << level) / width;
  const u0 = tx * scale - 1.0, u1 = u0 + scale, v0 = ty * scale - 1.0, v1 = v0 + scale;
  const bounds = [[1, 0, -u0, 0], [-1, 0, u1, 0], [0, 1, -v0, 0], [0, -1, v1, 0]];
  let nearest = INF;
  for (const side of sides) {
    let cutting = 0;
    let outside = false;
    for (const plane of bounds) {
      let count = 0;
      for (const v of side) count += distanceTo(plane, v) >= 0.0 ? 1 : 0;
      outside = outside || count === 0;
      cutting += count === side.length ? 0 : 1;
    }
    if (outside) continue;
    let poly = side;
    if (cutting !== 0) {
      for (const plane of bounds) {
        poly = clip(poly, plane);
        if (poly.length === 0) break;
      }
    }
    for (const v of poly) nearest = Math.min(nearest, v[2]);
  }
  return nearest === INF ? null : nearest;
}

function texelHidden(pyramid, sides, level, tx, ty) {
  const width = 1 << (pyramid.length - 1);
  const nearest = nearestInTexel(sides, width, level, tx, ty);
  if (nearest === null) return true;
  const size = width >> level;
  if (nearest > pyramid[level][ty * size + tx] + DEPTH_MARGIN) return true;
  if (level === 0) return false;
  for (let dy = 0; dy < 2; dy++) {
    for (let dx = 0; dx < 2; dx++) if (!texelHidden(pyramid, sides, level - 1, 2 * tx + dx, 2 * ty + dy)) return false;
  }
  return true;
}

function clippedSides(face, eye, box) {
  const sides = [];
  for (const side of SIDES) {
    let poly = side.map(index => toFace(face, corner(box, index), eye));
    for (const plane of FRUSTUM) {
      poly = clip(poly, plane);
      if (poly.length === 0) break;
    }
    if (poly.length !== 0) sides.push(poly);
  }
  return sides;
}

function screenRect(polys) {
  let loU = INF, hiU = -INF, loV = INF, hiV = -INF;
  for (const poly of polys) {
    for (const v of poly) {
      loU = Math.min(loU, v[0] / v[2]); hiU = Math.max(hiU, v[0] / v[2]);
      loV = Math.min(loV, v[1] / v[2]); hiV = Math.max(hiV, v[1] / v[2]);
    }
  }
  return [loU, hiU, loV, hiV];
}

// Returns 'unseen', 'visible' or 'hidden' for one box on one face.
function judge(pyramid, face, eye, box) {
  const sides = clippedSides(face, eye, box);
  if (sides.length === 0) return 'unseen';
  return texelHidden(pyramid, sides, pyramid.length - 1, 0, 0) ? 'hidden' : 'visible';
}

function zoomOn(face, eye, box) {
  const [loU, hiU, loV, hiV] = screenRect(clippedSides(face, eye, box));
  const extent = Math.max(hiU - loU, hiV - loV);
  if (!Number.isFinite(extent) || extent * 0.5 * SIZE >= ZOOM_PIXELS) return null;
  return { ...face, centreU: face.centreU + face.scale * (loU + hiU) * 0.5, centreV: face.centreV + face.scale * (loV + hiV) * 0.5,
    scale: face.scale * Math.max(extent * ZOOM_PAD, ZOOM_MIN_HALF) };
}

function mayAppear(face, eye, box) {
  for (const plane of FRUSTUM) {
    let allOut = true;
    for (let i = 0; i < 8 && allOut; i++) allOut = distanceTo(plane, toFace(face, corner(box, i), eye)) < 0.0;
    if (allOut) return false;
  }
  return true;
}

// Constraint: triangles are sorted along a Morton curve of their centres and grouped in runs of CLUSTER, as the C++ bake does.
function clusterTriangles(triangles) {
  const lo = [INF, INF, INF], hi = [-INF, -INF, -INF];
  for (const t of triangles) for (const p of t) for (let a = 0; a < 3; a++) { lo[a] = Math.min(lo[a], p[a]); hi[a] = Math.max(hi[a], p[a]); }
  const keys = triangles.map((t, i) => {
    let key = 0;
    for (let a = 0; a < 3; a++) {
      const centre = (t[0][a] + t[1][a] + t[2][a]) / 3.0;
      const span = hi[a] - lo[a];
      const unit = span > 0.0 ? clamp((centre - lo[a]) / span, 0.0, 1.0) : 0.0;
      const cell = Math.trunc(unit * 1023.0);
      for (let bit = 0; bit < 10; bit++) key |= ((cell >> bit) & 1) << (3 * bit + a);
    }
    return [key >>> 0, i];
  });
  keys.sort((x, y) => x[0] - y[0] || x[1] - y[1]);
  const sorted = keys.map(([, i]) => triangles[i]);
  const clusters = [];
  for (let begin = 0; begin < sorted.length; begin += CLUSTER) {
    const cluster = { box: { lo: [INF, INF, INF], hi: [-INF, -INF, -INF] }, begin, end: Math.min(begin + CLUSTER, sorted.length) };
    for (let t = cluster.begin; t < cluster.end; t++) {
      for (const p of sorted[t]) for (let a = 0; a < 3; a++) { cluster.box.lo[a] = Math.min(cluster.box.lo[a], p[a]); cluster.box.hi[a] = Math.max(cluster.box.hi[a], p[a]); }
    }
    clusters.push(cluster);
  }
  return { sorted, clusters };
}

function clusterSkipped(cluster, face, eye, scope) {
  const corners = [];
  let beyond = true;
  for (let c = 0; c < 8; c++) {
    corners.push(toFace(face, corner(cluster.box, c), eye));
    beyond = beyond && corners[c][2] > scope.far;
  }
  if (beyond) return true;
  const outside = plane => corners.every(p => distanceTo(plane, p) < 0.0);
  return KEEP.some(outside) || scope.rect.some(outside);
}

const pixelOf = s => Math.trunc(clamp(Math.floor((s + 1.0) * 0.5 * SIZE), 0.0, SIZE - 1));
const binOf = s => Math.trunc(pixelOf(s) / BIN_PIXELS);

function touchesScope(scope, loU, hiU, loV, hiV) {
  const x0 = binOf(loU), x1 = binOf(hiU) + 1, y0 = binOf(loV), y1 = binOf(hiV) + 1;
  const at = (x, y) => scope.bins[y * (BINS + 1) + x];
  return at(x1, y1) + at(x0, y0) !== at(x0, y1) + at(x1, y0);
}

function projectTriangle(world, face, eye, scope) {
  let poly = world.map(p => toFace(face, p, eye));
  if (KEEP.some(plane => poly.every(v => distanceTo(plane, v) < 0.0))) return null;
  poly = clip(poly, FRUSTUM[0]);
  if (poly.length < 3) return null;
  const [loU, hiU, loV, hiV] = screenRect([poly]);
  const projected = { v: poly, nearest: Math.min(...poly.map(v => v[2])), loU, hiU, loV, hiV };
  if (projected.nearest > scope.far) return null;
  if (!touchesScope(scope, loU, hiU, loV, hiV)) return null;
  return projected;
}

function projectFace(triangles, clusters, face, eye, scope) {
  const out = [];
  if (scope.empty) return out;
  for (const cluster of clusters) {
    if (clusterSkipped(cluster, face, eye, scope)) continue;
    for (let t = cluster.begin; t < cluster.end; t++) {
      const projected = projectTriangle(triangles[t], face, eye, scope);
      if (projected) out.push(projected);
    }
  }
  return out;
}

function renderFace(projected, zoom, side, window, far = INF) {
  const depth = new Float64Array(side * side).fill(INF);
  const loU = zoom.centreU - zoom.scale, hiU = zoom.centreU + zoom.scale, loV = zoom.centreV - zoom.scale, hiV = zoom.centreV + zoom.scale;
  for (const item of projected) {
    if (!(item.nearest <= far) || item.hiU < loU || item.loU > hiU || item.hiV < loV || item.loV > hiV) continue;
    const v = item.v.map(p => [(p[0] - zoom.centreU * p[2]) / zoom.scale, (p[1] - zoom.centreV * p[2]) / zoom.scale, p[2]]);
    for (let i = 2; i < v.length; i++) raster(depth, side, window, v[0], v[i - 1], v[i]);
  }
  return depth;
}

function farLimit(face, eye, box) {
  let far = -INF;
  for (let c = 0; c < 8; c++) far = Math.max(far, toFace(face, corner(box, c), eye)[2]);
  return far + DEPTH_MARGIN + FAR_SLACK;
}

function scopeOf(face, eye, solids, candidates) {
  const scope = { mask: new Uint8Array(SIZE * SIZE), bins: new Uint32Array((BINS + 1) * (BINS + 1)), far: -INF, rect: [], window: [], empty: true };
  const marks = new Int32Array((SIZE + 1) * (SIZE + 1));
  for (const i of candidates) {
    scope.far = Math.max(scope.far, farLimit(face, eye, solids[i]));
    const [loU, hiU, loV, hiV] = screenRect(clippedSides(face, eye, solids[i]));
    if (!(loU <= hiU) || !(loV <= hiV)) continue;
    const x0 = pixelOf(loU) - Math.min(pixelOf(loU), SCOPE_PIXELS), y0 = pixelOf(loV) - Math.min(pixelOf(loV), SCOPE_PIXELS);
    const x1 = Math.min(pixelOf(hiU) + SCOPE_PIXELS, SIZE - 1) + 1, y1 = Math.min(pixelOf(hiV) + SCOPE_PIXELS, SIZE - 1) + 1;
    marks[y0 * (SIZE + 1) + x0]++; marks[y0 * (SIZE + 1) + x1]--; marks[y1 * (SIZE + 1) + x0]--; marks[y1 * (SIZE + 1) + x1]++;
  }
  const wanted = new Uint8Array(BINS * BINS);
  const row = new Int32Array(SIZE + 1);
  for (let y = 0; y < SIZE; y++) {
    let run = 0;
    for (let x = 0; x < SIZE; x++) {
      row[x] += marks[y * (SIZE + 1) + x];
      run += row[x];
      if (run <= 0) continue;
      scope.mask[y * SIZE + x] = 1;
      const bx = Math.trunc(x / BIN_PIXELS), by = Math.trunc(y / BIN_PIXELS);
      for (let ny = Math.max(by - 1, 0); ny <= Math.min(by + 1, BINS - 1); ny++) {
        for (let nx = Math.max(bx - 1, 0); nx <= Math.min(bx + 1, BINS - 1); nx++) wanted[ny * BINS + nx] = 1;
      }
    }
  }
  let bx0 = BINS, bx1 = 0, by0 = BINS, by1 = 0;
  for (let y = 0; y < BINS; y++) {
    for (let x = 0; x < BINS; x++) {
      if (wanted[y * BINS + x]) { bx0 = Math.min(bx0, x); bx1 = Math.max(bx1, x); by0 = Math.min(by0, y); by1 = Math.max(by1, y); }
      scope.bins[(y + 1) * (BINS + 1) + x + 1] = wanted[y * BINS + x] + scope.bins[y * (BINS + 1) + x + 1] + scope.bins[(y + 1) * (BINS + 1) + x] - scope.bins[y * (BINS + 1) + x];
    }
  }
  scope.empty = bx0 > bx1;
  scope.window = [bx0 * BIN_PIXELS, (bx1 + 1) * BIN_PIXELS - 1, by0 * BIN_PIXELS, (by1 + 1) * BIN_PIXELS - 1];
  const step = 2.0 / BINS;
  const edge = (bin, upper) => {
    const at = (upper ? bin + 1 : bin) * step - 1.0;
    if (!upper && bin === 0) return at - KEEP_MARGIN;
    if (upper && bin + 1 === BINS) return at + KEEP_MARGIN;
    return at;
  };
  const u0 = edge(bx0, false), u1 = edge(bx1, true), v0 = edge(by0, false), v1 = edge(by1, true);
  scope.rect = [[1, 0, -u0, 0], [-1, 0, u1, 0], [0, 1, -v0, 0], [0, -1, v1, 0]];
  return scope;
}

// Constraint: eyes lie on a grid over the volume, both ends included, at most MAX_EYES_PER_AXIS per axis; an inverted or non-finite volume gives no eyes.
export function hizSamplePoints(volume) {
  const v = volume.map(f32);
  const count = [];
  for (let a = 0; a < 3; a++) {
    if (!Number.isFinite(v[a]) || !Number.isFinite(v[3 + a]) || v[a] > v[3 + a]) return [];
    const length = v[3 + a] - v[a];
    count.push(length > 0.0 ? Math.trunc(clamp(Math.ceil(length / VIEW_STEP) + 1.0, 2.0, MAX_EYES_PER_AXIS[a])) : 1);
  }
  const at = (a, i) => f32(count[a] === 1 ? (v[a] + v[3 + a]) * 0.5 : v[a] + (v[3 + a] - v[a]) * i / (count[a] - 1));
  const points = [];
  for (let iz = 0; iz < count[2]; iz++) for (let iy = 0; iy < count[1]; iy++) for (let ix = 0; ix < count[0]; ix++) points.push([at(0, ix), at(1, iy), at(2, iz)]);
  return points;
}

// Constraint: one flag per box, 1 when the box is hidden from every eye; occluders are xyz triangles in any winding.
export function hizHidden(occluders, boxes, eyes) {
  const hidden = new Uint8Array(boxes.length).fill(1);
  const triangles = [];
  for (const t of occluders) {
    const tri = [[f32(t[0]), f32(t[1]), f32(t[2])], [f32(t[3]), f32(t[4]), f32(t[5])], [f32(t[6]), f32(t[7]), f32(t[8])]];
    if (tri.every(finite3)) triangles.push(tri);
  }
  const views = eyes.map(e => e.map(f32)).filter(finite3);
  if (triangles.length === 0 || views.length === 0) return hidden.fill(0);
  const { sorted, clusters } = clusterTriangles(triangles);
  let remaining = 0;
  const solids = boxes.map((b, i) => {
    const box = b.map(f32);
    const solid = { lo: box.slice(0, 3), hi: box.slice(3) };
    solid.usable = finite3(solid.lo) && finite3(solid.hi) && box[0] <= box[3] && box[1] <= box[4] && box[2] <= box[5];
    hidden[i] = solid.usable ? 1 : 0;
    remaining += hidden[i];
    return solid;
  });
  for (const eye of views) {
    if (remaining === 0) break;
    const seen = new Uint8Array(boxes.length);
    const judged = new Uint8Array(boxes.length);
    solids.forEach((solid, i) => { if (hidden[i] && inside(solid, eye)) seen[i] = 1; });
    for (let f = 0; f < 6; f++) {
      const face = faceOf(f);
      const candidates = [];
      solids.forEach((solid, i) => { if (hidden[i] && !seen[i] && mayAppear(face, eye, solid)) candidates.push(i); });
      if (candidates.length === 0) continue;
      const scope = scopeOf(face, eye, solids, candidates);
      const projected = projectFace(sorted, clusters, face, eye, scope);
      const pyramid = buildPyramid(renderFace(projected, face, SIZE, scope.window), SIZE, scope.mask);
      for (const i of candidates) {
        let verdict = judge(pyramid, face, eye, solids[i]);
        if (verdict === 'visible') {
          const zoomed = zoomOn(face, eye, solids[i]);
          if (zoomed) verdict = judge(buildPyramid(renderFace(projected, zoomed, ZOOM_SIZE, ZOOM_WINDOW, farLimit(face, eye, solids[i])), ZOOM_SIZE), zoomed, eye, solids[i]);
        }
        if (verdict === 'visible') seen[i] = 1;
        if (verdict !== 'unseen') judged[i] = 1;
      }
    }
    solids.forEach((_, i) => {
      if (hidden[i] && (seen[i] || !judged[i])) { hidden[i] = 0; remaining--; }
    });
  }
  return hidden;
}

// Constraint: the eyes cover the cell box when there is one, otherwise the extent of the objects and occluders padded by one view margin.
export function viewVolume({ cellBox, objects = [], occluders = [] }) {
  if (cellBox) return cellBox.map(f32);
  const volume = [INF, INF, INF, -INF, -INF, -INF];
  const grow = (x, y, z) => {
    const p = [f32(x), f32(y), f32(z)];
    if (!finite3(p)) return;
    for (let a = 0; a < 3; a++) { volume[a] = Math.min(volume[a], p[a]); volume[3 + a] = Math.max(volume[3 + a], p[a]); }
  };
  for (const object of objects) { grow(object.box[0], object.box[1], object.box[2]); grow(object.box[3], object.box[4], object.box[5]); }
  for (const t of occluders) for (let v = 0; v < 3; v++) grow(t[3 * v], t[3 * v + 1], t[3 * v + 2]);
  for (let a = 0; a < 3; a++) { volume[a] = f32(volume[a] - VIEW_MARGIN); volume[3 + a] = f32(volume[3 + a] + VIEW_MARGIN); }
  return volume;
}

// Constraint: the same integer-only generator runs in Radicle/tests/assets/test_previs_uvd_hiz.cpp, and both sides must produce these flags, so the JS and C++ bakes cannot drift apart unnoticed.
export const PARITY_EXPECTED = ['0000', '01', '000', '1010', '00', '10'];

export function parityScenes() {
  let state = 2165;
  const ri = (lo, hi) => { state = ((Math.imul(state, 1103515245) + 12345) >>> 0) & 0x7fffffff; return lo + (state % (hi - lo + 1)); };
  const eyes = hizSamplePoints([-400, -400, -200, 400, 400, 200]);
  return Array.from({ length: 6 }, (_, scene) => {
    const triangles = [];
    for (let walls = ri(2, 6); walls > 0; walls--) {
      const axis = ri(0, 2), at = ri(-300, 300), a0 = ri(-400, 300), a1 = a0 + ri(20, 500), b0 = ri(-400, 300), b1 = b0 + ri(20, 500);
      const p = (u, v) => { const q = [0, 0, 0]; q[axis] = at; q[(axis + 1) % 3] = u; q[(axis + 2) % 3] = v; return q; };
      triangles.push([...p(a0, b0), ...p(a1, b0), ...p(a1, b1)], [...p(a0, b0), ...p(a1, b1), ...p(a0, b1)]);
    }
    const boxes = [];
    for (let count = ri(2, 6); count > 0; count--) {
      const lo = [ri(-400, 380), ri(-400, 380), ri(-200, 180)];
      const box = [...lo, lo[0] + ri(2, 120), lo[1] + ri(2, 120), lo[2] + ri(2, 120)];
      boxes.push(box);
      if (ri(0, 1) === 0) continue;
      const pad = ri(2, 40);
      const [x0, y0, z0, x1, y1, z1] = [box[0] - pad, box[1] - pad, box[2] - pad, box[3] + pad, box[4] + pad, box[5] + pad];
      const shell = [[x1, y0, z0, x1, y1, z0, x1, y1, z1], [x1, y0, z0, x1, y1, z1, x1, y0, z1], [x0, y0, z0, x0, y0, z1, x0, y1, z1],
        [x0, y0, z0, x0, y1, z1, x0, y1, z0], [x0, y1, z0, x0, y1, z1, x1, y1, z1], [x0, y1, z0, x1, y1, z1, x1, y1, z0],
        [x0, y0, z0, x1, y0, z0, x1, y0, z1], [x0, y0, z0, x1, y0, z1, x0, y0, z1], [x0, y0, z1, x1, y0, z1, x1, y1, z1],
        [x0, y0, z1, x1, y1, z1, x0, y1, z1], [x0, y0, z0, x0, y1, z0, x1, y1, z0], [x0, y0, z0, x1, y1, z0, x1, y0, z0]];
      if (ri(0, 3) === 0) shell.splice(ri(0, 11), 1);
      triangles.push(...shell);
    }
    return { hidden: Array.from(hizHidden(triangles, boxes, eyes)).join(''), expected: PARITY_EXPECTED[scene] };
  });
}
