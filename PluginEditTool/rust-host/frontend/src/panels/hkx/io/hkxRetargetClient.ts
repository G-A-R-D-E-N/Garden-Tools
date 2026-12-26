import type { HkxHost } from '../../../core/backend';
import '../hkxHost';

declare module '../../../core/hosts/hkx' {
  interface HkxHost {
    RetargetClip?(clipPath: string, sourceSkeletonPath: string, targetSkeletonPath: string, outputPath: string,
                  boneMap?: string | null, matchNames?: boolean, overwrite?: boolean, feet?: string | null,
                  grips?: string | null, sourcePosePath?: string, targetPosePath?: string): Promise<string>;
    RetargetBatch?(clipFolder: string, sourceSkeletonPath: string, targetSkeletonPath: string, outputFolder: string,
                   boneMap?: string | null, matchNames?: boolean, overwrite?: boolean, feet?: string | null,
                   grips?: string | null, sourcePosePath?: string, targetPosePath?: string): Promise<string>;
  }
}

export interface HkxBonePair {
  source: string;
  target: string;
}

export interface HkxLimb {
  root: string;
  middle: string;
  end: string;
}

export interface HkxGripRow extends HkxLimb {
  anchor: string;
  holdWithin: string;
  releaseBeyond: string;
}

export interface HkxRetargetReply {
  ok: boolean;
  status: string;
  message: string;
  source_bones: string[];
  target_bones: string[];
  mapped: HkxBonePair[];
  unmatched_source: string[];
  unmatched_target: string[];
  clips: number;
  frames: number;
  tracks: number;
  scale: number;
  additive: boolean;
  converted_from_ps4: boolean;
  limbs_skipped: boolean;
  unreached: number;
  saved: boolean;
  out: string;
}

export interface HkxBatchReply {
  total: number;
  saved: number;
  saved_clips: { clip: string; limbs_skipped: boolean; unreached: number }[];
  failed: { clip: string; reason: string }[];
  out: string;
}

export interface HkxRetargetRequest {
  clipPath: string;
  sourcePath: string;
  targetPath: string;
  outputPath: string;
  boneMap: HkxBonePair[];
  matchNames: boolean;
  overwrite: boolean;
  feet: HkxLimb[];
  grips: HkxGripRow[];
  sourcePosePath: string;
  targetPosePath: string;
}

const limbNames = (limb: HkxLimb) => ({ root: limb.root.trim(), middle: limb.middle.trim(), end: limb.end.trim() });

const gripOptions = (grip: HkxGripRow) => ({
  ...limbNames(grip),
  anchor: grip.anchor.trim(),
  ...(grip.holdWithin.trim() ? { hold_within: Number(grip.holdWithin) } : {}),
  ...(grip.releaseBeyond.trim() ? { release_beyond: Number(grip.releaseBeyond) } : {}),
});

type HostArgs = Parameters<NonNullable<HkxHost['RetargetClip']>>;

const hostArgs = (request: HkxRetargetRequest): HostArgs => [
  request.clipPath.trim(), request.sourcePath.trim(), request.targetPath.trim(), request.outputPath.trim(),
  JSON.stringify(request.boneMap), request.matchNames, request.overwrite,
  JSON.stringify(request.feet.map(limbNames)), JSON.stringify(request.grips.map(gripOptions)),
  request.sourcePosePath.trim(), request.targetPosePath.trim(),
];

function parseReply<T>(raw: unknown): T {
  const value = (typeof raw === 'string' ? JSON.parse(raw) : raw) as T & { error?: string };
  if (value.error) throw new Error(value.error);
  return value;
}

export async function retargetClip(host: HkxHost, request: HkxRetargetRequest): Promise<HkxRetargetReply> {
  if (!host.RetargetClip) throw new Error('this host build cannot retarget an animation');
  const value = parseReply<HkxRetargetReply>(await host.RetargetClip(...hostArgs(request)));
  if (!Array.isArray(value.target_bones) || !Array.isArray(value.mapped)) {
    throw new Error('the host reply is not a retarget report');
  }
  return value;
}

export async function retargetBatch(host: HkxHost, request: HkxRetargetRequest): Promise<HkxBatchReply> {
  if (!host.RetargetBatch) throw new Error('this host build cannot retarget a folder');
  const value = parseReply<HkxBatchReply>(await host.RetargetBatch(...hostArgs(request)));
  if (!Array.isArray(value.failed) || !Array.isArray(value.saved_clips)) {
    throw new Error('the host reply is not a batch report');
  }
  return value;
}

export function describeRetarget(reply: HkxRetargetReply): string {
  if (!reply.saved) {
    return `${reply.mapped.length} of ${reply.target_bones.length} target bones mapped; ` +
      `${reply.unmatched_source.length} source bones unused.`;
  }
  const notes = [
    `Saved ${reply.out}: ${reply.tracks} tracks, ${reply.frames} frames, root motion scaled by ${reply.scale.toFixed(3)}; ` +
      `${reply.unmatched_target.length} target bones left at their reference pose, ` +
      `${reply.unmatched_source.length} source bones unused.`,
  ];
  if (reply.clips > 1) notes.push(`${reply.clips} clips in the file were retargeted.`);
  if (reply.additive) notes.push('Additive clip: written as deltas.');
  if (reply.limbs_skipped) notes.push('Feet and hands were not applied to the additive clip.');
  if (reply.unreached > 0) notes.push(`${reply.unreached} limb goals were out of reach.`);
  if (reply.converted_from_ps4) notes.push('Read from a PS4 file and written for PC.');
  return notes.join(' ');
}

export function describeBatch(reply: HkxBatchReply): string {
  const notes = [`Saved ${reply.saved} of ${reply.total} clips to ${reply.out}.`];
  const skipped = reply.saved_clips.filter(clip => clip.limbs_skipped).length;
  const short = reply.saved_clips.filter(clip => clip.unreached > 0).length;
  if (skipped > 0) notes.push(`Feet and hands were not applied to ${skipped} additive clips.`);
  if (short > 0) notes.push(`${short} clips had limb goals out of reach.`);
  return notes.join(' ');
}
