import type { HkxAuthoringModel, HkxBehaviorEdit } from './behaviorAuthoringClient';

export type BgsNodeKind = 'add_clip' | 'add_blender' | 'add_selector' | 'add_modifier';

export interface BgsNodeDraft {
  kind: BgsNodeKind;
  name: string;
  anim: string;
}

function linkEdit(model: HkxAuthoringModel, from: number, to: number, stateName: (nextId: number) => string): HkxBehaviorEdit | null {
  const blenderIdx = model.blenders.findIndex(b => b.node === from);
  if (blenderIdx >= 0) return { kind: 'add_blend_child', index: blenderIdx, node: to, real: 0.5 };
  if (model.nodes[from]?.class_name === 'hkbManualSelectorGenerator') return { kind: 'add_selector_child', node: from, value: to };
  const smIdx = model.state_machines.findIndex(m => m.node === from);
  if (smIdx < 0) return null;
  const existingIds = model.states.filter(s => s.state_machine === smIdx).map(s => s.state_id);
  const nextId = existingIds.length > 0 ? Math.max(...existingIds) + 1 : 0;
  return { kind: 'add_state', state_machine: smIdx, name: stateName(nextId), value: nextId, node: to };
}

export function dropEdit(model: HkxAuthoringModel, from: number, to: number): HkxBehaviorEdit | null {
  if (from === to || !model.nodes[from]) return null;
  return linkEdit(model, from, to, nextId => model.nodes[to]?.name || `State_${nextId}`);
}

export function createNodeEdits(model: HkxAuthoringModel, draft: BgsNodeDraft, sourceNode: number | null): HkxBehaviorEdit[] {
  const name = draft.name.trim();
  const created: HkxBehaviorEdit = draft.kind === 'add_clip'
    ? { kind: 'add_clip', name, secondary_name: draft.anim.trim() || 'Animations\\Idle.hkx', flags: 1, real: 1 }
    : { kind: draft.kind, name };
  const link = sourceNode !== null ? linkEdit(model, sourceNode, model.nodes.length, () => name) : null;
  return link ? [created, link] : [created];
}
