export type NavVertex = [number, number, number];

export interface NavTriangle { v: [number, number, number]; flags: number; clearance: number; traversal: number }

export interface NavModel { vertices: NavVertex[]; triangles: NavTriangle[] }

export const NAV_FLAG_EXTRA_EDGE = 0x7;
export const NAV_FLAG_DELETED = 0x8;
export const NAV_FLAG_PREFERRED = 0x40;
export const NAV_FLAG_DOOR = 0x400;
export const NAV_FLAG_VISITED = 0x800;
export const NAV_FLAG_COVER_EDGE = 0x10000;
export const NAV_MAX_TRIANGLES = 32767;
export const NAV_MAX_VERTICES = 65535;

export type NavEdit = { model: NavModel; error?: undefined } | { error: string; model?: undefined };

const failed = (error: string): NavEdit => ({ error });

export const cloneModel = (m: NavModel): NavModel => ({
  vertices: m.vertices.map(v => [...v] as NavVertex),
  triangles: m.triangles.map(t => ({ ...t, v: [...t.v] as NavTriangle['v'] })),
});

export const crossZ = (a: NavVertex, b: NavVertex, c: NavVertex): number =>
  (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);

export const triangleVertices = (m: NavModel, t: number): [NavVertex, NavVertex, NavVertex] | null => {
  const tri = m.triangles[t];
  if (!tri) return null;
  const [a, b, c] = tri.v.map(i => m.vertices[i]);
  return a && b && c ? [a, b, c] : null;
};

export const isBadTriangle = (m: NavModel, t: number): boolean => {
  const p = triangleVertices(m, t);
  return p === null || crossZ(p[0], p[1], p[2]) <= 1e-3;
};

export const NAV_COLOURS = { normal: 0x4a90d9, preferred: 0xffd400, link: 0x30d060, bad: 0xff3030, deleted: 0x666666 } as const;

export const triangleColour = (flags: number, bad: boolean): number => {
  if (flags & NAV_FLAG_DELETED) return NAV_COLOURS.deleted;
  if (bad) return NAV_COLOURS.bad;
  if (flags & NAV_FLAG_PREFERRED) return NAV_COLOURS.preferred;
  if (flags & (NAV_FLAG_DOOR | NAV_FLAG_EXTRA_EDGE)) return NAV_COLOURS.link;
  return NAV_COLOURS.normal;
};

export const addVertex = (m: NavModel, p: NavVertex): NavEdit & { index?: number } => {
  if (m.vertices.length >= NAV_MAX_VERTICES) return failed('A navmesh holds at most 65535 vertices.');
  const model = cloneModel(m);
  model.vertices.push([...p]);
  return { model, index: model.vertices.length - 1 };
};

export const moveVertices = (m: NavModel, indices: readonly number[], delta: NavVertex): NavModel => {
  const model = cloneModel(m);
  for (const i of indices) {
    const v = model.vertices[i];
    if (v) { v[0] += delta[0]; v[1] += delta[1]; v[2] += delta[2]; }
  }
  return model;
};

export const setVertices = (m: NavModel, positions: ReadonlyMap<number, NavVertex>): NavModel => {
  const model = cloneModel(m);
  for (const [i, p] of positions) if (model.vertices[i]) model.vertices[i] = [...p];
  return model;
};

export const makeTriangle = (m: NavModel, a: number, b: number, c: number): NavEdit => {
  if (new Set([a, b, c]).size !== 3) return failed('A triangle needs three different vertices.');
  if (![a, b, c].every(i => m.vertices[i])) return failed('A triangle vertex does not exist.');
  if (m.triangles.length >= NAV_MAX_TRIANGLES) return failed('A navmesh holds at most 32767 triangles.');
  const key = [a, b, c].sort((x, y) => x - y).join(',');
  if (m.triangles.some(t => [...t.v].sort((x, y) => x - y).join(',') === key)) {
    return failed('That triangle already exists.');
  }
  const z = crossZ(m.vertices[a], m.vertices[b], m.vertices[c]);
  if (Math.abs(z) < 1e-3) return failed('The three vertices are in a line.');
  const model = cloneModel(m);
  const v: NavTriangle['v'] = z > 0 ? [a, b, c] : [a, c, b];
  model.triangles.push({ v, flags: NAV_FLAG_VISITED, clearance: 0, traversal: 0 });
  return { model };
};

export const deleteTriangles = (m: NavModel, indices: readonly number[]): NavModel => {
  const drop = new Set(indices);
  const model = cloneModel(m);
  model.triangles = model.triangles.filter((_, i) => !drop.has(i));
  return model;
};

export const deleteVertices = (m: NavModel, indices: readonly number[]): NavModel => {
  const drop = new Set(indices);
  const remap = new Map<number, number>();
  const model: NavModel = { vertices: [], triangles: [] };
  m.vertices.forEach((v, i) => {
    if (drop.has(i)) return;
    remap.set(i, model.vertices.length);
    model.vertices.push([...v]);
  });
  for (const t of m.triangles) {
    if (t.v.some(i => drop.has(i))) continue;
    model.triangles.push({ ...t, v: t.v.map(i => remap.get(i) as number) as NavTriangle['v'] });
  }
  return model;
};

export const edgeNeighbour = (m: NavModel, tri: number, slot: number): { tri: number; slot: number } | null => {
  const t = m.triangles[tri];
  if (!t) return null;
  const from = t.v[slot];
  const to = t.v[(slot + 1) % 3];
  for (let i = 0; i < m.triangles.length; i += 1) {
    if (i === tri) continue;
    const o = m.triangles[i];
    for (let s = 0; s < 3; s += 1) if (o.v[s] === to && o.v[(s + 1) % 3] === from) return { tri: i, slot: s };
  }
  return null;
};

export const hasCover = (t: NavTriangle, slot: number): boolean => ((t.flags >>> 16) & (1 << slot)) !== 0;

export const edgeSlot = (m: NavModel, edge: readonly [number, number]): { tri: number; slot: number } | null => {
  for (let i = 0; i < m.triangles.length; i += 1) {
    const t = m.triangles[i];
    for (let s = 0; s < 3; s += 1) if (t.v[s] === edge[0] && t.v[(s + 1) % 3] === edge[1]) return { tri: i, slot: s };
  }
  return null;
};

export const isBoundaryEdge = (m: NavModel, tri: number, slot: number): boolean => {
  const t = m.triangles[tri];
  return !!t && (t.flags & (1 << slot)) === 0 && edgeNeighbour(m, tri, slot) === null;
};

export type CoverTarget = { tri: number; slot: number; covered: boolean };

export const coverTarget = (m: NavModel, edge: readonly [number, number] | null): CoverTarget | string => {
  const at = edge ? edgeSlot(m, edge) : null;
  if (!at) return 'Select an edge first.';
  if (!isBoundaryEdge(m, at.tri, at.slot)) {
    return 'Only a border edge (no neighbouring triangle, portal or door link) can carry cover.';
  }
  return { ...at, covered: hasCover(m.triangles[at.tri], at.slot) };
};

export const flipEdge = (m: NavModel, tri: number, slot: number): NavEdit => {
  const other = edgeNeighbour(m, tri, slot);
  if (!other) return failed('That edge is on the border; only an edge shared by two triangles can be flipped.');
  const t1 = m.triangles[tri];
  const t2 = m.triangles[other.tri];
  const p = t1.v[slot];
  const q = t1.v[(slot + 1) % 3];
  const r = t1.v[(slot + 2) % 3];
  const s = t2.v[(other.slot + 2) % 3];
  const [vp, vq, vr, vs] = [p, q, r, s].map(i => m.vertices[i]);
  if (crossZ(vr, vp, vs) <= 1e-3 || crossZ(vr, vs, vq) <= 1e-3) {
    return failed('The two triangles do not form a convex quad, so the edge cannot be flipped.');
  }
  const model = cloneModel(m);
  model.triangles[tri].v = [r, p, s];
  model.triangles[other.tri].v = [r, s, q];
  return { model };
};

export const togglePreferred = (m: NavModel, indices: readonly number[]): NavModel => {
  const model = cloneModel(m);
  const chosen = indices.filter(i => model.triangles[i]);
  const allOn = chosen.length > 0 && chosen.every(i => model.triangles[i].flags & NAV_FLAG_PREFERRED);
  for (const i of chosen) {
    if (allOn) model.triangles[i].flags &= ~NAV_FLAG_PREFERRED;
    else model.triangles[i].flags |= NAV_FLAG_PREFERRED;
  }
  return model;
};

export const geometryPayload = (m: NavModel) => ({
  vertices: m.vertices,
  triangles: m.triangles.map(t => ({ v: t.v, flags: t.flags, clearance: t.clearance, traversal: t.traversal })),
});
