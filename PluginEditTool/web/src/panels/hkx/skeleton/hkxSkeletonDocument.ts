import type { HkxHost } from '../../../core/backend';
import '../hkxHost';
import { parsed, fixed } from '../hkxParse';

export interface HkxBoneInfo {
  index: number;
  name: string;
  parent: number;
  depth: number;
  children: number[];
  opposite: string;
  lock?: boolean;
  translation?: number[];
  rotation?: number[];
  scale?: number[];
}

export interface HkxSkeletonDocument {
  name: string;
  bone_count: number;
  has_reference_pose: boolean;
  roots: string[];
  bones: HkxBoneInfo[];
  diagnostics: string[];
  changed?: boolean;
  source_hash?: string;
  saveable?: boolean;
  save_refusal?: string | null;
  saved?: boolean;
  path?: string;
}

export async function readSkeletonDocument(host: HkxHost, skeletonPath: string): Promise<HkxSkeletonDocument> {
  if (!host.SkeletonDocument) throw new Error('this host build cannot read a skeleton document');
  const document = parsed<HkxSkeletonDocument & { error?: string }>(await host.SkeletonDocument(skeletonPath));
  if (!Array.isArray(document.bones)) throw new Error('skeleton document has no bone list');
  return document;
}

export type HkxSkeletonEditKind = 'rename' | 'reparent' | 'remove' | 'set_pose' | 'set_lock';

export async function editSkeleton(host: HkxHost, skeletonPath: string, kind: HkxSkeletonEditKind, bone: number,
                                  name: string, parent: number): Promise<HkxSkeletonDocument> {
  if (!host.SkeletonEdit) throw new Error('this host build cannot edit a skeleton');
  const document = parsed<HkxSkeletonDocument & { error?: string }>(
    await host.SkeletonEdit(skeletonPath, kind, bone, name, parent));
  if (!Array.isArray(document.bones)) throw new Error('edited skeleton has no bone list');
  return document;
}

export interface HkxPendingEdit {
  kind: HkxSkeletonEditKind;
  bone: number;
  name?: string;
  parent?: number;
  translation?: number[];
  rotation?: number[];
  scale?: number[];
  locked?: boolean;
}

export const describePendingEdit = (edit: HkxPendingEdit): string =>
  edit.kind === 'rename' ? `rename bone ${edit.bone} to ${edit.name ?? ''}`
    : edit.kind === 'reparent' ? `reparent bone ${edit.bone} under ${(edit.parent ?? -1) < 0 ? 'the root' : `bone ${edit.parent}`}`
      : edit.kind === 'set_pose' ? `set reference pose of bone ${edit.bone} to translation ${(edit.translation ?? []).join(', ')}, rotation ${(edit.rotation ?? []).join(', ')}, scale ${(edit.scale ?? []).join(', ')}`
        : edit.kind === 'set_lock' ? `${edit.locked ? 'lock' : 'unlock'} translation of bone ${edit.bone}`
          : `remove bone ${edit.bone}`;

export const parseVector = (text: string, size: number, label: string): number[] => {
  const values = text.split(/[\s,]+/).filter(part => part.length > 0).map(Number);
  if (values.length !== size || !values.every(Number.isFinite)) throw new Error(`${label} needs ${size} numbers`);
  return values;
};

export async function previewSkeletonEdits(host: HkxHost, skeletonPath: string,
                                          edits: HkxPendingEdit[]): Promise<HkxSkeletonDocument> {
  if (!host.SkeletonPreview) throw new Error('this host build cannot preview skeleton edits');
  const document = parsed<HkxSkeletonDocument & { error?: string }>(
    await host.SkeletonPreview(skeletonPath, JSON.stringify(edits)));
  if (!Array.isArray(document.bones)) throw new Error('edited skeleton has no bone list');
  return document;
}

export async function saveSkeleton(host: HkxHost, skeletonPath: string, edits: HkxPendingEdit[],
                                  outputPath: string, expectedHash: string): Promise<HkxSkeletonDocument> {
  if (!host.SkeletonSave) throw new Error('this host build cannot save a skeleton');
  const document = parsed<HkxSkeletonDocument & { error?: string }>(
    await host.SkeletonSave(skeletonPath, JSON.stringify(edits), outputPath, expectedHash));
  if (document.saved === false) return document;
  if (document.saved !== true || !Array.isArray(document.bones)) throw new Error('the host did not confirm the save');
  return document;
}

export const describeBone = (bone: HkxBoneInfo): string =>
  `${'  '.repeat(bone.depth)}${bone.index}: ${bone.name}` +
  (bone.parent >= 0 ? ` (parent ${bone.parent})` : ' (root)') +
  (bone.opposite ? ` pairs with ${bone.opposite}` : '') +
  (bone.lock ? ' translation locked' : '') +
  (bone.translation ? ` at ${bone.translation.map(value => fixed(value)).join(', ')}` : '');
