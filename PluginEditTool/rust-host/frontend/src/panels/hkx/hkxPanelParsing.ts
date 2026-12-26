import type { HkxAnimationInspect, HkxBone, HkxClipInfo, HkxPoseBoth } from '../../core/backend';

export type RigBone = HkxBone & { lock?: boolean };
type RigSlot = { name: string; named: boolean };
type RigFrame = { bone: number; has_frame: boolean };
type RigPartition = { name: string; named: boolean; start_bone: number; num_bones: number };
export type Rig = {
  name: string;
  bones: RigBone[];
  reference_floats?: number[];
  float_slots?: RigSlot[];
  local_frames?: RigFrame[];
  partitions?: RigPartition[];
};

export interface ClipInfo { duration: number; frameCount: number; }
export interface ClipHandle { skeleton: string; animation: string; }
export type HkxSectionTab = 'playback' | 'graph' | 'symbols' | 'character' | 'subgraph' | 'inspect' | 'convert';

export const HKX_TABS = [
  { id: 'playback', label: 'Playback' },
  { id: 'graph', label: 'Behavior Graph' },
  { id: 'symbols', label: 'Symbols' },
  { id: 'character', label: 'Character & Ragdoll' },
  { id: 'subgraph', label: 'Subgraph & Chain' },
  { id: 'inspect', label: 'Inspect & Tracks' },
  { id: 'convert', label: 'Convert & Export' },
];

export const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

export function parseHost<T extends { bones: HkxBone[] }>(raw: string | object): T {
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as T & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  if (!parsed.bones) throw new Error('no bones');
  return parsed;
}

const isFiniteNumber = (value: unknown): value is number => typeof value === 'number' && Number.isFinite(value);
const isFiniteVector = (value: unknown, length: number) =>
  Array.isArray(value) && value.length === length && value.every(isFiniteNumber);

function checkBones(bones: Array<Partial<HkxBone> | null>): void {
  for (const bone of bones) {
    if (!bone || !isFiniteVector(bone.translation, 3) || !isFiniteVector(bone.rotation, 4) || !isFiniteVector(bone.scale, 3)) {
      throw new Error(`no finite transform for bone "${bone?.name ?? ''}"`);
    }
  }
}

export function parseBoth(raw: string | object): HkxPoseBoth {
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as Partial<HkxPoseBoth> & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  if (!isFiniteNumber(parsed.duration)) throw new Error('clip duration is missing or not finite');
  if (!parsed.local || !parsed.model) throw new Error('no bones');
  checkBones(parsed.local);
  checkBones(parsed.model);
  return parsed as HkxPoseBoth;
}

export function parseClip(raw: string | object): HkxClipInfo {
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as Partial<HkxClipInfo> & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  if (!parsed.skeleton_match) throw new Error('no clip info');
  return parsed as HkxClipInfo;
}

export function parseInspect(raw: string | object): HkxAnimationInspect {
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as Partial<HkxAnimationInspect> & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  if (typeof parsed.kind !== 'string' || !parsed.kind) throw new Error('inspected clip has no kind');
  if (!isFiniteNumber(parsed.track_count) || !isFiniteNumber(parsed.annotation_count)) {
    throw new Error('inspected clip has no track or annotation count');
  }
  if (!Array.isArray(parsed.annotations)) throw new Error('inspected clip has no annotation tracks');
  return parsed as HkxAnimationInspect;
}

export function annotationSummary(inspect: HkxAnimationInspect): string {
  return inspect.annotations
    .map(track => `${track.name || 'Annotations'}: ${track.entries.map(entry => `${entry.time.toFixed(3)}s ${entry.text}`).join(', ')}`)
    .join(' · ');
}

export function matchNote(info: HkxClipInfo): string {
  if (info.skeleton_match === 'match') {
    return `Clip was authored for skeleton "${info.original_skeleton_name}", which matches the selected skeleton.`;
  }
  if (info.skeleton_match === 'mismatch') {
    return `Clip was authored for skeleton "${info.original_skeleton_name}", not "${info.skeleton_name}". `
      + 'The preview applies the clip to the bone indices of the selected skeleton, so the bones shown may not correspond.';
  }
  return 'Skeleton compatibility unverified: the clip or skeleton name is empty, or the clip holds more than one binding.';
}
