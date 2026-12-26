import type { HkxHost } from '../../../core/backend';
import '../hkxHost';

declare module '../../../core/hosts/hkx' {
  interface HkxHost {
    ConvertAsset?(path: string, targetVersion: string, outPath: string, expectedSource: string,
                  overwrite: boolean, pointerSize?: number, layout?: HkxPlatformLayout): Promise<string>;
    SaveGltfAnimation?(templatePath: string, skeletonPath: string, gltfPath: string, outputPath: string,
                      animation?: string | null, skin?: string | null, replaceAnnotations?: boolean | null,
                      replaceMotion?: boolean | null, overwrite?: boolean | null,
                      addTracks?: boolean | null): Promise<string>;
    ExportGltfAnimation?(clipPath: string, skeletonPath: string, outputPath: string, name?: string | null,
                        overwrite?: boolean | null): Promise<string>;
  }
}

export type HkxPlatformLayout = 'pc' | 'ps4';

export interface HkxConvertReply {
  ok: boolean;
  status: string;
  reason: string;
  source: string;
  source_version: string;
  target_version: string;
  same_version: boolean;
  evidence: string;
  objects: number;
  patched_objects: number;
  changed_total: number;
  changes: { object: number; class: string; member: string; before: string; after: string }[];
  opaque_classes: string[];
  diagnostics: { level: string; object: number; member: string; message: string }[];
  saved: boolean;
  out?: string;
  source_pointer_size?: number;
  target_pointer_size?: number;
  relaid_out?: boolean;
  derived_table_consistency_checked?: boolean;
  narrow_layout_measured?: boolean;
  round_trip_checked?: boolean;
  fields_compared?: boolean;
  relayout_blocks?: number;
  relayout_classes?: string[];
  layout?: HkxPlatformLayout;
}

export async function convertAsset(host: HkxHost, path: string, targetVersion: string, outPath: string,
                                   expectedSource: string, overwrite: boolean, pointerSize = 0,
                                   layout?: HkxPlatformLayout): Promise<HkxConvertReply> {
  if (!host.ConvertAsset) throw new Error('this host build cannot convert a Havok packfile');
  const platform: [HkxPlatformLayout?] = layout ? [layout] : [];
  const raw = await host.ConvertAsset(path, targetVersion, outPath, expectedSource, overwrite, pointerSize, ...platform);
  const reply = (typeof raw === 'string' ? JSON.parse(raw) : raw) as HkxConvertReply & { error?: string };
  if (reply.error) throw new Error(reply.error);
  if (typeof reply.status !== 'string') throw new Error('conversion reply has no status');
  if (pointerSize !== 0 && reply.ok && reply.target_pointer_size !== pointerSize) {
    throw new Error('this host build ignored the pointer size; update the host before converting pointer widths');
  }
  if (layout && reply.ok && reply.layout !== layout) {
    throw new Error('this host build ignored the platform layout; update the host before converting between PC and PS4');
  }
  return reply;
}

const describeLayout = (reply: HkxConvertReply): string =>
  `${reply.saved ? 'Saved' : 'Preview'}: ${reply.layout === 'ps4' ? 'PS4' : 'PC'} layout, ` +
  (reply.relaid_out
    ? `${reply.objects} objects rewritten (${reply.relayout_classes?.length ?? 0} classes)`
    : 'the file already has it, bytes unchanged');

export const describeConversion = (reply: HkxConvertReply): string =>
  reply.ok && reply.layout ? describeLayout(reply) : reply.ok
    ? `${reply.saved ? 'Saved' : 'Preview'}: ${reply.source_version} to ${reply.target_version}, ` +
      `${reply.changed_total} fields changed, ${reply.opaque_classes.length} classes left opaque` +
      (reply.relaid_out
        ? `, ${reply.source_pointer_size}-byte to ${reply.target_pointer_size}-byte pointers (${reply.relayout_classes?.length ?? 0} classes converted)` +
          `; 4-byte layout ${reply.narrow_layout_measured ? 'measured on a real 32-bit file' : 'derived, unverified'}` +
          `; derived-table consistency ${reply.derived_table_consistency_checked ? 'checked' : 'not checked'}` +
          `; field values ${reply.fields_compared ? 'compared' : 'not compared'}`
        : reply.same_version ? ' (same version, nothing to convert)' : '')
    : `Refused (${reply.status}): ${reply.reason}`;

export interface GltfSaveRequest {
  templatePath: string;
  skeletonPath: string;
  gltfPath: string;
  outputPath: string;
  animation: string;
  skin: string;
  replaceAnnotations: boolean;
  replaceMotion: boolean;
  overwrite: boolean;
  addTracks?: boolean;
}

export interface GltfSaveError {
  position: number;
  rotation: number;
  scale: number;
}

export interface GltfSaveReport {
  tracks: number;
  frames: number;
  frame_rate: number;
  duration: number;
  animated: string[];
  reference_tracks: string[];
  untracked_bones: string[];
  added_tracks?: string[];
  unmapped_joints: string[];
  rest_mismatch: string[];
  weight_channels: number;
  non_bone_channels: number;
  annotations_replaced: number;
  annotations_written: number;
  motion_replaced: boolean;
  motion_samples: number;
  binding_linked: boolean;
  binding_skeleton_name: string;
  skeleton_match: string;
  sampling_error: GltfSaveError;
  readback_error: GltfSaveError;
}

export interface GltfSaveResult {
  saved: boolean;
  output: string;
  overwrote: boolean;
  bytes: number;
  report: GltfSaveReport;
}

const REQUIRED: Array<['templatePath' | 'skeletonPath' | 'gltfPath' | 'outputPath', string]> = [
  ['templatePath', 'the template .hkx'],
  ['skeletonPath', 'the skeleton .hkx'],
  ['gltfPath', 'the glTF file'],
  ['outputPath', 'the output .hkx'],
];

export async function saveGltfAnimation(host: HkxHost, request: GltfSaveRequest): Promise<GltfSaveResult> {
  if (!host.SaveGltfAnimation) throw new Error('this host build cannot save a glTF animation');
  for (const [key, label] of REQUIRED) {
    if (!request[key].toString().trim()) throw new Error(`Pick ${label} first.`);
  }
  const raw = await host.SaveGltfAnimation(
    request.templatePath.trim(), request.skeletonPath.trim(), request.gltfPath.trim(), request.outputPath.trim(),
    request.animation.trim() || null, request.skin.trim() || null,
    request.replaceAnnotations, request.replaceMotion, request.overwrite, request.addTracks ?? false);
  const value = (typeof raw === 'string' ? JSON.parse(raw) : raw) as GltfSaveResult & { error?: string };
  if (value.error) throw new Error(value.error);
  if (value.saved !== true || !value.report) throw new Error('the host reply is not a saved animation');
  return value;
}

const names = (label: string, list: string[]): string => (list.length > 0 ? `; ${label}: ${list.join(', ')}` : '');

export const describeGltfSave = (result: GltfSaveResult): string => {
  const r = result.report;
  return `${result.overwrote ? 'Replaced' : 'Saved'} ${result.output} (${result.bytes} bytes): ` +
    `${r.tracks} tracks, ${r.frames} frames at ${r.frame_rate} fps, skeleton ${r.skeleton_match}` +
    `, ${r.annotations_written} annotations written (${r.annotations_replaced} replaced)` +
    `, root motion ${r.motion_samples > 0 ? `${r.motion_samples} samples` : 'none'}` +
    names('reference-pose tracks', r.reference_tracks) + names('not in the clip', r.untracked_bones) +
    names('tracks added', r.added_tracks ?? []) +
    names('glTF joints not in the skeleton', r.unmapped_joints) + names('rest pose differs', r.rest_mismatch) +
    `. Read back within ${r.readback_error.position.toFixed(4)} units and ${r.readback_error.rotation.toFixed(4)} rad.`;
};

export interface GltfExportRequest {
  clipPath: string;
  skeletonPath: string;
  outputPath: string;
  name: string;
  overwrite: boolean;
}

export interface GltfExportResult {
  saved: boolean;
  output: string;
  overwrote: boolean;
  bytes: number;
  report: {
    bones: number;
    animated: number;
    frames: number;
    frame_rate: number;
    duration: number;
    annotations_written: number;
    annotations_skipped: number;
    float_tracks: number;
    root_motion: boolean;
  };
}

export async function exportGltfAnimation(host: HkxHost, request: GltfExportRequest): Promise<GltfExportResult> {
  if (!host.ExportGltfAnimation) throw new Error('this host build cannot export a glTF animation');
  if (!request.clipPath.trim()) throw new Error('Pick the clip .hkx first.');
  if (!request.skeletonPath.trim()) throw new Error('Pick the skeleton .hkx first.');
  if (!request.outputPath.trim()) throw new Error('Pick the output .glb first.');
  const raw = await host.ExportGltfAnimation(
    request.clipPath.trim(), request.skeletonPath.trim(), request.outputPath.trim(),
    request.name.trim() || null, request.overwrite);
  const value = (typeof raw === 'string' ? JSON.parse(raw) : raw) as GltfExportResult & { error?: string };
  if (value.error) throw new Error(value.error);
  if (value.saved !== true || !value.report) throw new Error('the host reply is not an exported animation');
  return value;
}

export const describeGltfExport = (result: GltfExportResult): string => {
  const r = result.report;
  return `${result.overwrote ? 'Replaced' : 'Saved'} ${result.output} (${result.bytes} bytes): ` +
    `${r.animated} of ${r.bones} bones animated, ${r.frames} frames at ${Number(r.frame_rate.toFixed(3))} fps` +
    `, ${r.annotations_written} annotations` +
    (r.annotations_skipped > 0 ? ` (${r.annotations_skipped} unreadable ones left out)` : '') +
    `, root motion ${r.root_motion ? 'baked into the root bone' : 'none'}` +
    (r.float_tracks > 0 ? `; ${r.float_tracks} float tracks are not exported` : '') + '.';
};
