import {
  BLEND_CHILD_OWNER, BLENDER_OWNER, CLIP_OWNER, runPosition, transitionOfWire,
  type HkxAuthoringModel, type HkxBehaviorEdit,
} from './behaviorAuthoringClient';
import { generatorOfNodeId } from './behaviorGeneratorCanvas';

export interface Pending {
  state_machine: number;
  state: number;
  toState: number;
}

export interface BehaviorDrafts {
  pendingEvent: number;
  outPath: string;
  overwrite: boolean;
  newEvent: string;
  newState: { name: string; id: string; node: string };
  newVariable: string;
  newVariableType: number;
  renameAt: number;
  renameTo: string;
  newBindingPath: string;
  newBindingVariable: number;
}

export type PatchDrafts = (patch: Partial<BehaviorDrafts>) => void;
export type QueueEdit = (edit: HkxBehaviorEdit) => void;

export const ownerOf = (node: string): number | null => (/^[sw]\d+$/.test(node) ? (node[0] === 'w' ? -1 : Number(node.slice(1))) : null);

export const pickedGeneratorOf = (selected: string | undefined): number | null => (selected ? generatorOfNodeId(selected) : null);

export const stateIdOf = (model: HkxAuthoringModel | null, index: number) => model?.states[index]?.state_id ?? 0;

export function generatorRootOf(model: HkxAuthoringModel | null, pickedState: number | null, machine: number): number {
  if (!model) return -1;
  const picked = pickedState !== null && pickedState >= 0
    ? model.states[pickedState]?.generator_node
    : model.state_machines[machine]?.node ?? model.root_node;
  return picked ?? -1;
}

export function connection(model: HkxAuthoringModel, machine: number, from: { node: string; pin: string }, to: { node: string }):
    { pending: Pending } | { edit: HkxBehaviorEdit } | null {
  const owner = ownerOf(from.node);
  const target = ownerOf(to.node);
  if (owner === null || target === null || target < 0) return null;
  if (from.pin === 'new') return { pending: { state_machine: machine, state: owner, toState: target } };
  const at = Number(from.pin.slice(1));
  const run = model.transitions.filter(t => t.state_machine === machine && t.state === owner);
  const row = run[at];
  if (!row || !/^t\d+$/.test(from.pin)) return null;
  return { edit: { kind: 'set_transition', state_machine: machine, state: owner, index: at,
                   transition: { ...row, to_state_id: stateIdOf(model, target) } } };
}

export function removalEdits(model: HkxAuthoringModel, wires: string[]): HkxBehaviorEdit[] {
  const picks = wires.map(transitionOfWire).filter((n): n is number => n !== null);
  const found = picks.map(n => runPosition(model, n)).filter((p): p is NonNullable<typeof p> => p !== null);
  found.sort((a, b) => b.index - a.index);
  return found.map(p => ({ kind: 'remove_transition', ...p }));
}

const MACHINE_OWNER = 1;
const STATE_OWNER = 2;

export interface BindingOwner { kind: number; index: number }

export function bindingOwnerOf(model: HkxAuthoringModel, generator: number | null, state: number | null): BindingOwner | null {
  if (generator !== null) {
    const clip = model.clips.findIndex(c => c.node === generator);
    if (clip >= 0) return { kind: CLIP_OWNER, index: clip };
    const blender = model.blenders.findIndex(b => b.node === generator);
    if (blender >= 0) return { kind: BLENDER_OWNER, index: blender };
    const machine = model.state_machines.findIndex(m => m.node === generator);
    if (machine >= 0) return { kind: MACHINE_OWNER, index: machine };
  }
  return state !== null && state >= 0 && model.states[state] ? { kind: STATE_OWNER, index: state } : null;
}

export interface FieldOption { label: string; flags: number; index: number; name: string; current: number | undefined; whole: boolean }

const fieldOption = (label: string, flags: number, index: number, name: string, current: number | undefined, whole = false): FieldOption =>
  ({ label, flags, index, name, current, whole });

export function fieldOptions(model: HkxAuthoringModel, generator: number | null): FieldOption[] {
  if (generator === null) return [];
  const clip = model.clips.findIndex(c => c.node === generator);
  if (clip >= 0) {
    const c = model.clips[clip];
    return [
      fieldOption('playback speed', CLIP_OWNER, clip, 'playbackSpeed', c.playback_speed),
      fieldOption('start time', CLIP_OWNER, clip, 'startTime', c.start_time),
      fieldOption('crop start', CLIP_OWNER, clip, 'cropStartAmountLocalTime', c.crop_start),
      fieldOption('crop end', CLIP_OWNER, clip, 'cropEndAmountLocalTime', c.crop_end),
      fieldOption('enforced duration', CLIP_OWNER, clip, 'enforcedDuration', c.enforced_duration),
      fieldOption('mode (0 single, 1 looping, 2 user controlled, 3 ping pong)', CLIP_OWNER, clip, 'mode', c.mode, true),
      fieldOption('flags (0 to 63)', CLIP_OWNER, clip, 'flags', c.flags, true),
    ];
  }
  const blender = model.blenders.findIndex(b => b.node === generator);
  if (blender < 0) return [];
  const b = model.blenders[blender];
  const children = model.blend_children.slice(b.first_child, b.first_child + b.child_count).flatMap((c, at) => [
    fieldOption(`child ${at} weight`, BLEND_CHILD_OWNER, b.first_child + at, 'weight', c.weight),
    fieldOption(`child ${at} world from model weight`, BLEND_CHILD_OWNER, b.first_child + at, 'worldFromModelWeight', c.world_from_model_weight),
  ]);
  return [
    fieldOption('blend parameter', BLENDER_OWNER, blender, 'blendParameter', b.blend_parameter),
    fieldOption('min cyclic blend parameter', BLENDER_OWNER, blender, 'minCyclicBlendParameter', b.min_cyclic_blend_parameter),
    fieldOption('max cyclic blend parameter', BLENDER_OWNER, blender, 'maxCyclicBlendParameter', b.max_cyclic_blend_parameter),
    ...children,
  ];
}
