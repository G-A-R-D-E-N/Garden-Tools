import type { CellHost, NavmeshAction } from '../../../core/backend';
import { geometryPayload, type NavModel, type NavTriangle, type NavVertex } from './navmeshModel';

const PAGE = 2000;

export interface NavmeshEntry { formKey: string; persistent: boolean; vertexCount: number; triangleCount: number; error?: string }

export interface NavmeshProblem { Code: string; Severity: string; Description: string; triangle: number; edge: number; count: number }

export type GenerateSettings = { cellSize: number; agentHeight: number; agentRadius: number; maxClimb: number; maxSlope: number };

export const DEFAULT_GENERATE: GenerateSettings = { cellSize: 48, agentHeight: 128, agentRadius: 35, maxClimb: 24, maxSlope: 45 };

const parse = (text: string): Record<string, unknown> => {
  const value: unknown = JSON.parse(text);
  if (value === null || typeof value !== 'object') throw new Error('Unexpected navmesh reply');
  const record = value as Record<string, unknown>;
  if (typeof record.error === 'string') throw new Error(record.error);
  return record;
};

export async function listNavmeshes(cell: CellHost, cellKey: string): Promise<NavmeshEntry[]> {
  const info = parse(await cell.GetNavmeshInfo(cellKey));
  const rows = (info.navmeshes as Record<string, unknown>[] | undefined) ?? [];
  return rows.map(r => ({
    formKey: String(r.formKey),
    persistent: r.persistent === true,
    vertexCount: Number(r.vertexCount ?? 0),
    triangleCount: Number(r.triangleCount ?? 0),
    error: typeof r.error === 'string' ? r.error : undefined,
  }));
}

async function pages(
  read: (offset: number, limit: number) => Promise<string>,
): Promise<Record<string, unknown>[]> {
  const out: Record<string, unknown>[] = [];
  for (let offset = 0; ; offset += PAGE) {
    const page = parse(await read(offset, PAGE));
    const items = (page.items as Record<string, unknown>[] | undefined) ?? [];
    out.push(...items);
    if (items.length === 0 || out.length >= Number(page.total ?? 0)) return out;
  }
}

export async function loadNavmesh(cell: CellHost, navmesh: string): Promise<NavModel> {
  const vertices = await pages((o, l) => cell.GetNavmeshVertices(navmesh, o, l));
  const triangles = await pages((o, l) => cell.GetNavmeshTriangles(navmesh, o, l));
  return {
    vertices: vertices.map(v => [Number(v.x), Number(v.y), Number(v.z)] as NavVertex),
    triangles: triangles.map(t => ({
      v: (t.vertices as number[]).map(Number) as NavTriangle['v'],
      flags: Number(t.flags ?? 0),
      clearance: Number(t.clearance ?? 0),
      traversal: Number(t.traversal ?? 0),
    })),
  };
}

export async function checkNavmesh(cell: CellHost, navmesh: string): Promise<NavmeshProblem[]> {
  if (!cell.CheckNavmesh) throw new Error('Navmesh checks are not available in this host.');
  const rows: unknown = JSON.parse(await cell.CheckNavmesh(navmesh));
  if (!Array.isArray(rows)) throw new Error('Unexpected navmesh check reply');
  return rows.map(r => ({
    Code: String(r.Code), Severity: String(r.Severity), Description: String(r.Description),
    triangle: Number(r.triangle ?? -1), edge: Number(r.edge ?? -1), count: Number(r.count ?? 1),
  }));
}

export async function runNavmeshAction(
  cell: CellHost, action: NavmeshAction, patch: string, cellKey: string, navmesh: string,
  params: Record<string, unknown> = {},
): Promise<Record<string, unknown>> {
  if (!cell[action]) throw new Error(`${action} is not available in this host.`);
  return parse(await cell[action]!(patch, cellKey, navmesh, JSON.stringify(params)));
}

export const saveGeometry = (cell: CellHost, patch: string, cellKey: string, navmesh: string, model: NavModel) =>
  runNavmeshAction(cell, 'SetNavmeshGeometry', patch, cellKey, navmesh, geometryPayload(model));

export const isMasterNavmesh = (navmesh: string, patch: string): boolean =>
  navmesh.slice(navmesh.indexOf(':') + 1).toLowerCase() !== patch.toLowerCase();

export const problemSummary = (rows: readonly NavmeshProblem[]): string => {
  if (rows.length === 0) return 'No problems found.';
  const counts = new Map<string, number>();
  for (const r of rows) counts.set(r.Code, (counts.get(r.Code) ?? 0) + 1);
  return [...counts].map(([code, n]) => `${code} x${n}`).join(', ');
};
