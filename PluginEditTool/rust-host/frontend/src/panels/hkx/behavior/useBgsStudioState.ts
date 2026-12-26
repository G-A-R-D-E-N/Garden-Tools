import { useState } from 'react';
import type { HkxAuthoringModel, HkxBehaviorEdit } from './behaviorAuthoringClient';
import { createNodeEdits, dropEdit, type BgsNodeDraft } from './bgsGraphEdits';

type StoredDraft = Omit<BgsNodeDraft, 'anim'> & { anim: string | null };

export function useBgsCreate(pickedClip: string | null) {
  const [open, setOpen] = useState(false);
  const [sourceNode, setSourceNode] = useState<number | null>(null);
  const [stored, setDraft] = useState<StoredDraft>({ kind: 'add_clip', name: '', anim: null });
  const draft: BgsNodeDraft = { ...stored, anim: stored.anim ?? pickedClip ?? 'Animations\\Idle.hkx' };
  const patch = (change: Partial<StoredDraft>) => setDraft(d => ({ ...d, ...change }));
  const commit = (model: HkxAuthoringModel | null, onQueueEdit: (edit: HkxBehaviorEdit) => void): number | null => {
    if (!model || !draft.name.trim()) return null;
    const newNodeIndex = model.nodes.length;
    for (const edit of createNodeEdits(model, draft, sourceNode)) onQueueEdit(edit);
    patch({ name: '', anim: null });
    setOpen(false);
    setSourceNode(null);
    return newNodeIndex;
  };
  const applyPickedClip = () => {
    if (!pickedClip) return;
    const stem = pickedClip.split('\\').pop()?.replace(/\.hkx$/i, '') ?? '';
    patch({ anim: null, name: draft.name.trim() ? draft.name : stem });
  };
  return { open, setOpen, sourceNode, setSourceNode, draft, patch, commit, pickedClip, applyPickedClip, animTyped: stored.anim !== null };
}

export function useBgsTree() {
  const [expandedAll, setExpandedAll] = useState(true);
  const [limit, setLimit] = useState(600);
  const [collapsed, setCollapsed] = useState<Set<number>>(() => new Set());
  return { expandedAll, setExpandedAll, limit, setLimit, collapsed, setCollapsed };
}

export function useBgsDrag(model: HkxAuthoringModel | null, onQueueEdit: (edit: HkxBehaviorEdit) => void,
  endPan: () => void, create: ReturnType<typeof useBgsCreate>) {
  const [dragFrom, setDragFrom] = useState<number | null>(null);
  return {
    from: dragFrom,
    start: setDragFrom,
    drop: (targetIdx: number) => {
      setDragFrom(null);
      const edit = dragFrom !== null && model ? dropEdit(model, dragFrom, targetIdx) : null;
      if (edit) onQueueEdit(edit);
    },
    end: () => {
      endPan();
      if (dragFrom !== null) {
        create.setSourceNode(dragFrom);
        create.setOpen(true);
        setDragFrom(null);
      }
    },
  };
}
