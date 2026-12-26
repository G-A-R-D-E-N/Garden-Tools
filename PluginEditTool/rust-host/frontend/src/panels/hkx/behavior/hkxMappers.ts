import type { HkxHost } from '../../../core/backend';
import '../hkxHost';
import { parsed, fixed } from '../hkxParse';

export interface HkxMapperPose {
  translation: Array<number | null>;
  rotation: Array<number | null>;
  scale: Array<number | null>;
}

export interface HkxMapperRow {
  bone_a: number;
  bone_b: number;
  bone_a_name: string;
  bone_b_name: string;
  transform: HkxMapperPose;
  recomputed?: HkxMapperPose;
  translation_delta?: number | null;
  rotation_delta?: number | null;
  recompute_error?: string;
}

export interface HkxMapperChain {
  start_bone_a: number;
  end_bone_a: number;
  start_bone_b: number;
  end_bone_b: number;
}

export interface HkxSkeletonMapperView {
  object_index: number;
  skeleton_a: { name: string; bone_count: number };
  skeleton_b: { name: string; bone_count: number };
  mapping_type: number;
  keep_unmapped_local: boolean;
  unmapped_bones: number[];
  rows: HkxMapperRow[];
  chains: HkxMapperChain[];
  row_total: number;
  chain_total: number;
}

export interface HkxMapperFile {
  mapper_count: number;
  recompute: boolean;
  source_sha256?: string;
  mappers: HkxSkeletonMapperView[];
}

export async function readMappers(host: HkxHost, path: string, recompute: boolean, limit: number): Promise<HkxMapperFile> {
  if (!host.ReadMappers) throw new Error('this host build cannot read skeleton mappers');
  const file = parsed<HkxMapperFile & { error?: string }>(await host.ReadMappers(path, recompute, limit));
  if (!Array.isArray(file.mappers)) throw new Error('mapper reply has no mapper list');
  return file;
}

export const describeMappers = (file: HkxMapperFile): string =>
  `${file.mapper_count} mapper${file.mapper_count === 1 ? '' : 's'}: ` +
  file.mappers.map(mapper => `${mapper.skeleton_a.name} to ${mapper.skeleton_b.name}, ` +
    `${mapper.rows.length} of ${mapper.row_total} rows, ${mapper.chains.length} of ${mapper.chain_total} chains`).join('; ');

export const describeMapperRow = (row: HkxMapperRow): string =>
  `${row.bone_a} ${row.bone_a_name || '(no name)'} from ${row.bone_b} ${row.bone_b_name || '(no name)'}` +
  `: ${row.transform.translation.map(fixed).join(', ')}` +
  (row.recompute_error ? ` (cannot recompute: ${row.recompute_error})`
    : row.translation_delta !== undefined && row.rotation_delta !== undefined
      ? ` (recomputed gap ${row.translation_delta === null ? '-' : row.translation_delta.toFixed(4)} units, ${row.rotation_delta === null ? '-' : row.rotation_delta.toFixed(4)} rad)` : '');
