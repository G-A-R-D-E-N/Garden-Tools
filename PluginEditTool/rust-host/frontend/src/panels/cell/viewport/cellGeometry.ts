import type { CellHost, CellPlacedReference } from '../../../core/backend';
import type { NifGeo } from '../../nif/nifGeo';
import { errorText } from '../../../core/errors';

export type CellGeoMap = Record<string, NifGeo | { error: string }>;

export type CellModelPart = NonNullable<CellPlacedReference['scolParts']>[number];

const ACTOR_PART_PLACEMENT = [{ x: 0, y: 0, z: 0, rx: 0, ry: 0, rz: 0, scale: 1 }];

export function modelPartsOf(ref: Pick<CellPlacedReference, 'scolParts' | 'actorParts'>): CellModelPart[] {
  const actor = (ref.actorParts ?? []).map(modelPath => ({ modelPath, placements: ACTOR_PART_PLACEMENT }));
  return [...(ref.scolParts ?? []), ...actor];
}

export function referenceModelPaths(refs: readonly CellPlacedReference[]): string[] {
  const paths: string[] = [];
  for (const r of refs) {
    if (r.modelPath) paths.push(r.modelPath);
    for (const part of modelPartsOf(r)) paths.push(part.modelPath);
  }
  return Array.from(new Set(paths));
}

export function missingModelPaths(refs: readonly CellPlacedReference[], geometry: CellGeoMap): string[] {
  return referenceModelPaths(refs).filter(path => !(path in geometry));
}

// The host refuses more than 256 models in one call.
export async function getGeometryBatched(
  cell: Pick<CellHost, 'GetGeometryBatch'>,
  paths: string[],
): Promise<{ geometry: CellGeoMap; error?: string }> {
  const geometry: CellGeoMap = {};
  for (let i = 0; i < paths.length; i += 256) {
    const raw = await cell.GetGeometryBatch(JSON.stringify(paths.slice(i, i + 256)));
    const parsed = JSON.parse(raw) as { geometry?: CellGeoMap; error?: string };
    if (parsed.error) return { geometry, error: parsed.error };
    Object.assign(geometry, parsed.geometry);
  }
  return { geometry };
}

export async function fetchMissingGeometry(
  cell: Pick<CellHost, 'GetGeometryBatch'> | null,
  refs: readonly CellPlacedReference[],
  geometry: CellGeoMap,
  live: () => boolean,
  log: (line: string) => void,
): Promise<CellGeoMap | null> {
  const missing = missingModelPaths(refs, geometry);
  if (!cell || missing.length === 0) return null;
  log(`• geometry: converting ${missing.length} mesh(es) for the new reference(s)`);
  try {
    const parsed = await getGeometryBatched(cell, missing);
    if (!live()) return null;
    if (parsed.error) {
      log('✗ geometry batch: ' + parsed.error);
      return null;
    }
    const fetched: CellGeoMap = {};
    for (const path of missing) fetched[path] = parsed.geometry[path] ?? { error: 'no geometry returned' };
    const failed = missing.filter(path => 'error' in fetched[path]).length;
    log(`• geometry: ${missing.length - failed}/${missing.length} new mesh(es) resolved, ${failed} failed`);
    return fetched;
  } catch (e) {
    if (live()) log('✗ geometry batch: ' + errorText(e));
    return null;
  }
}
