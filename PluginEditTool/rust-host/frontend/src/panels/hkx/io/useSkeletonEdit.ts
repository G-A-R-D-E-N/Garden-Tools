import { useState } from 'react';
import type { HkxHost } from '../../../core/backend';
import { messageOf } from '../hkxPanelParsing';
import { describePendingEdit, parseVector, previewSkeletonEdits, readSkeletonDocument, saveSkeleton, type HkxPendingEdit, type HkxSkeletonEditKind } from '../skeleton/hkxSkeletonDocument';
import type { PackSources } from './usePackSources';
import type { PackTask } from './usePackTask';

type PoseLane = 'translation' | 'rotation' | 'scale';

interface EditForm {
  kind: HkxSkeletonEditKind;
  bone: number;
  name: string;
  parent: number;
  locked: boolean;
  pose: (lane: PoseLane) => string;
}

function buildEdit({ kind, bone, name, parent, locked, pose }: EditForm): HkxPendingEdit {
  if (kind === 'rename') return { kind, bone, name };
  if (kind === 'reparent') return { kind, bone, parent };
  if (kind === 'set_pose') {
    return {
      kind, bone,
      translation: parseVector(pose('translation'), 3, 'translation'),
      rotation: parseVector(pose('rotation'), 4, 'rotation'),
      scale: parseVector(pose('scale'), 3, 'scale'),
    };
  }
  if (kind === 'set_lock') return { kind, bone, locked };
  return { kind, bone };
}

export function useSkeletonEdit(host: HkxHost | undefined, sources: PackSources, task: PackTask) {
  const { skeleton, document, setDocument, pending, setPending, typeSkeleton } = sources;
  const { setNotice, run } = task;
  const [editKind, setEditKind] = useState<HkxSkeletonEditKind>('rename');
  const [editBone, setEditBone] = useState(0);
  const [editName, setEditName] = useState('');
  const [editParent, setEditParent] = useState(-1);
  const [poseText, setPoseText] = useState<{ translation: string; rotation: string; scale: string } | null>(null);
  const [editLocked, setEditLocked] = useState(true);
  const [baseHash, setBaseHash] = useState('');
  const [saveTo, setSaveTo] = useState('');

  const loadDocument = async () => {
    if (!host || !skeleton.trim()) return;
    await run(async () => {
      const found = await readSkeletonDocument(host, skeleton.trim());
      setDocument(found);
      setPending([]);
      setBaseHash(found.source_hash ?? '');
      setNotice(`${found.bone_count} bones, ${found.roots.length} roots, reference pose ${found.has_reference_pose ? 'present' : 'absent'}`);
    }, () => { setDocument(null); setPending([]); });
  };

  const poseField = (lane: PoseLane) => poseText?.[lane] ?? (document?.bones[editBone]?.[lane] ?? []).join(', ');

  const typePose = (lane: PoseLane, value: string) => setPoseText({
    translation: poseField('translation'), rotation: poseField('rotation'), scale: poseField('scale'),
    [lane]: value,
  });

  const applyEdit = async () => {
    if (!host || !skeleton.trim()) return;
    await run(async () => {
      const edit = buildEdit({ kind: editKind, bone: editBone, name: editName, parent: editParent, locked: editLocked, pose: poseField });
      const next = [...pending, edit];
      const found = await previewSkeletonEdits(host, skeleton.trim(), next);
      if (document && JSON.stringify(found.bones) === JSON.stringify(document.bones)) {
        setNotice(`${describePendingEdit(edit)} changes nothing, so it was not added`);
        return;
      }
      setDocument(found);
      setPending(next);
      setPoseText(null);
      setNotice(`${describePendingEdit(next[next.length - 1])}: ${found.bone_count} bones remain, ${next.length} unsaved, nothing is written until Save`);
    });
  };

  const saveEdits = async () => {
    if (!host || !skeleton.trim() || pending.length === 0) return;
    await run(async () => {
      const found = await saveSkeleton(host, skeleton.trim(), pending, saveTo.trim(), baseHash);
      if (found.saved !== true) {
        setNotice('Nothing was saved: the edits change nothing');
        return;
      }
      typeSkeleton(found.path ?? skeleton);
      setDocument(found);
      setBaseHash(found.source_hash ?? '');
      setPending([]);
      setSaveTo('');
      setNotice(`Saved ${pending.length} edits to ${found.path ?? skeleton}: ${found.bone_count} bones read back`);
    }, undefined, e => `Not saved, the file is unchanged and the ${pending.length} edits are kept: ${messageOf(e)}`);
  };

  const discardEdits = async () => {
    setNotice('');
    await loadDocument();
  };

  return {
    editKind, setEditKind, editBone, setEditBone, editName, setEditName, editParent, setEditParent,
    editLocked, setEditLocked, setPoseText, poseField, typePose, saveTo, setSaveTo,
    loadDocument, applyEdit, saveEdits, discardEdits,
  };
}

export type SkeletonEdit = ReturnType<typeof useSkeletonEdit>;
