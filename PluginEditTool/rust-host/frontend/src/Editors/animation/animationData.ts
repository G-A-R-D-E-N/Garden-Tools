import type { Backend } from '../../core/backend';
import type { HelpTopic } from '../help/helpTopic';
import { oneOf, type Hints, type Section } from '../record/recordModel';

export interface IdleTreeNode {
  formKey: string;
  type: 'IDLE' | 'AACT';
  editorId: string;
  plugin: string;
  parent: string | null;
  previous: string | null;
  behaviorGraph: string;
  animationEvent: string;
  animationFile: string;
  conditions: number;
  malformed: boolean;
  children: string[];
}

export interface IdleTree {
  nodes: Map<string, IdleTreeNode>;
  roots: string[];
}

export interface IdleMove {
  parent: string;
  previous: string;
}

export const IDLE_REFS = 'IDLE,AACT';

export const IDLE_SECTIONS: Section[] = [
  { id: 'idle', title: 'Idle', match: oneOf('EDID', 'BehaviorGraph', 'AnimationEvent', 'AnimationFile', 'Flags') },
  { id: 'timing', title: 'Timing', hint: 'How often the idle may loop, and how long the game waits before it can play it again.',
    match: oneOf('LoopMin', 'LoopMax', 'ReplayDelay', 'GroupSection') },
  { id: 'tree', title: 'Place in the tree', hint: 'Change the place with the move buttons beside the tree, which keep the order of the other idles intact.',
    match: oneOf('Parent', 'Previous') },
];

export const IDLE_FLAGS = [
  { bit: 0, name: 'Parent' },
  { bit: 1, name: 'Sequence' },
  { bit: 2, name: 'No attacking' },
  { bit: 3, name: 'Blocking' },
];

export const IDLE_HINTS: Hints = {
  BehaviorGraph: { label: 'Behaviour graph (.hkx)', note: 'The behaviour file the animation event is sent to, under Meshes.' },
  AnimationEvent: { label: 'Animation event', note: 'The event the behaviour graph receives when this idle plays.' },
  AnimationFile: { label: 'Animation file', note: 'The animation this idle plays, when it names one directly.' },
  Flags: { flags: IDLE_FLAGS },
  LoopMin: { label: 'Loop at least' },
  LoopMax: { label: 'Loop at most' },
  ReplayDelay: { label: 'Replay delay (seconds)' },
  GroupSection: { label: 'Group section' },
  Parent: { readonly: true, refTypes: IDLE_REFS, label: 'Parent' },
  Previous: { readonly: true, refTypes: IDLE_REFS, label: 'Previous sibling' },
};

export const ANIMATION_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'idle-tree',
    title: 'Idle animation tree',
    body: 'The game picks an idle by walking the tree. It starts at an action, checks each child in order and plays the first one whose conditions pass. When that idle has children, it carries on into them. So an idle near the top of a list wins over the ones below it.',
    related: ['idle-move'],
  },
  {
    id: 'idle-move',
    title: 'Moving an idle',
    body: 'Each idle names its parent and the sibling before it. Moving an idle changes that idle and at most two of its neighbours, and writes them to the plugin you pick as overrides. Moving an idle from the game files makes an override of it, so the game files stay as they are.',
    related: ['idle-tree'],
  },
];

export async function loadIdleTree(b: Backend): Promise<IdleTree> {
  const raw = JSON.parse(await b.GetIdleTree()) as { nodes: IdleTreeNode[]; roots: string[] };
  return { nodes: new Map(raw.nodes.map(node => [node.formKey, node])), roots: raw.roots };
}

export function siblingsOf(tree: IdleTree, node: IdleTreeNode): string[] {
  if (node.parent) return tree.nodes.get(node.parent)?.children ?? [];
  return tree.roots.filter(key => {
    const root = tree.nodes.get(key);
    return root?.type === 'IDLE' && root.parent === null;
  });
}

export interface IdleMoves {
  up?: IdleMove;
  down?: IdleMove;
  indent?: IdleMove;
  outdent?: IdleMove;
}

export function movesFor(tree: IdleTree, formKey: string): IdleMoves {
  const node = tree.nodes.get(formKey);
  if (!node || node.type !== 'IDLE') return {};
  const parent = node.parent ?? '';
  const siblings = siblingsOf(tree, node);
  const at = siblings.indexOf(formKey);
  const moves: IdleMoves = {};
  if (at > 0) moves.up = { parent, previous: at >= 2 ? siblings[at - 2] : '' };
  if (at >= 0 && at < siblings.length - 1) moves.down = { parent, previous: siblings[at + 1] };
  const before = at > 0 ? tree.nodes.get(siblings[at - 1]) : undefined;
  if (before && before.type === 'IDLE') {
    moves.indent = { parent: before.formKey, previous: before.children.at(-1) ?? '' };
  }
  const owner = node.parent ? tree.nodes.get(node.parent) : undefined;
  if (owner && owner.type === 'IDLE') moves.outdent = { parent: owner.parent ?? '', previous: owner.formKey };
  return moves;
}
