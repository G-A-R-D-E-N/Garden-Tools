import { hasCover, isBadTriangle, triangleColour, type NavModel } from './navmeshModel';

export interface NavSelection { vertices: number[]; triangles: number[]; edge: [number, number] | null }

export const EMPTY_SELECTION: NavSelection = { vertices: [], triangles: [], edge: null };

export interface NavBuffers {
  trianglePositions: Float32Array;
  triangleColours: Float32Array;
  edgePositions: Float32Array;
  vertexPositions: Float32Array;
  vertexColours: Float32Array;
  selectedEdge: Float32Array;
  coverEdges: Float32Array;
}

export const LIFT = 1.5;
const SELECTED_VERTEX = 0xff8a00;
const PLAIN_VERTEX = 0xffffff;

const rgb = (hex: number, mix = 0): [number, number, number] => {
  const c = [(hex >> 16) & 255, (hex >> 8) & 255, hex & 255].map(n => n / 255);
  return c.map(n => n + (1 - n) * mix) as [number, number, number];
};

export function buildBuffers(
  model: NavModel, selection: NavSelection, offset: readonly [number, number, number],
): NavBuffers {
  const at = (i: number): [number, number, number] | null => {
    const v = model.vertices[i];
    return v ? [v[0] - offset[0], v[1] - offset[1], v[2] - offset[2] + LIFT] : null;
  };
  const tris: number[] = [];
  const cols: number[] = [];
  const edges: number[] = [];
  const covers: number[] = [];
  const selectedTriangles = new Set(selection.triangles);
  model.triangles.forEach((t, i) => {
    const p = t.v.map(at);
    if (p.some(v => v === null)) return;
    const colour = rgb(triangleColour(t.flags, isBadTriangle(model, i)), selectedTriangles.has(i) ? 0.55 : 0);
    for (const v of p) { tris.push(...v!); cols.push(...colour); }
    for (let s = 0; s < 3; s += 1) {
      edges.push(...p[s]!, ...p[(s + 1) % 3]!);
      if (hasCover(t, s)) covers.push(...p[s]!, ...p[(s + 1) % 3]!);
    }
  });
  const selected = new Set(selection.vertices);
  const points: number[] = [];
  const pointColours: number[] = [];
  model.vertices.forEach((_, i) => {
    points.push(...at(i)!);
    pointColours.push(...rgb(selected.has(i) ? SELECTED_VERTEX : PLAIN_VERTEX));
  });
  const edge = selection.edge ? [at(selection.edge[0]), at(selection.edge[1])] : [];
  return {
    trianglePositions: new Float32Array(tris),
    triangleColours: new Float32Array(cols),
    edgePositions: new Float32Array(edges),
    vertexPositions: new Float32Array(points),
    vertexColours: new Float32Array(pointColours),
    selectedEdge: new Float32Array(edge.every(Boolean) ? edge.flatMap(v => v!) : []),
    coverEdges: new Float32Array(covers),
  };
}
