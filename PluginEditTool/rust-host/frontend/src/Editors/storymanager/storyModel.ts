import { isEmptyLinkValue, isOfficialMaster, ownerOf } from '../record/recordModel';
import type { HelpTopic } from '../help/helpTopic';

export const NODE_TYPES = ['SMQN', 'SMBN', 'SMEN'] as const;
export type NodeType = (typeof NODE_TYPES)[number];

export const NODE_NAMES: Record<NodeType, string> = { SMQN: 'Quest node', SMBN: 'Branch node', SMEN: 'Event node' };

export interface StoryNode {
  formKey: string;
  plugin: string;
  type: NodeType;
  editorId: string;
  parent: string;
  previous: string;
  unlinked?: boolean;
}

export interface StoryTreeNode extends StoryNode { children: StoryTreeNode[] }

interface GridDto {
  columns: string[];
  rows: { formKey: string; editorId?: string; cells: string[] }[];
}

export function parseGrid(raw: string, type: NodeType, plugin: string): StoryNode[] {
  const grid = JSON.parse(raw) as GridDto;
  const parentAt = grid.columns.indexOf(`${type}\\ParentNode`);
  const previousAt = grid.columns.indexOf(`${type}\\PreviousNode`);
  return grid.rows.map(row => ({
    formKey: row.formKey,
    plugin,
    type,
    editorId: row.editorId ?? '',
    parent: parentAt < 0 || isEmptyLinkValue(row.cells[parentAt] ?? '') ? '' : row.cells[parentAt],
    previous: previousAt < 0 || isEmptyLinkValue(row.cells[previousAt] ?? '') ? '' : row.cells[previousAt],
    unlinked: parentAt < 0 || previousAt < 0,
  }));
}

export function orderSiblings(nodes: StoryNode[]): StoryNode[] {
  const byPrevious = new Map<string, StoryNode[]>();
  for (const node of nodes) byPrevious.set(node.previous, [...(byPrevious.get(node.previous) ?? []), node]);
  const keys = new Set(nodes.map(n => n.formKey));
  const ordered: StoryNode[] = [];
  const seen = new Set<string>();
  const walk = (previous: string) => {
    for (const node of byPrevious.get(previous) ?? []) {
      if (seen.has(node.formKey)) continue;
      seen.add(node.formKey);
      ordered.push(node);
      walk(node.formKey);
    }
  };
  walk('');
  for (const node of nodes) {
    if (!keys.has(node.previous) && node.previous !== '' && !seen.has(node.formKey)) {
      seen.add(node.formKey);
      ordered.push(node);
      walk(node.formKey);
    }
  }
  for (const node of nodes) if (!seen.has(node.formKey)) ordered.push(node);
  return ordered;
}

export function buildTree(nodes: StoryNode[]): StoryTreeNode[] {
  const known = new Set(nodes.map(n => n.formKey));
  const kids = new Map<string, StoryNode[]>();
  for (const node of nodes) {
    const key = node.parent !== '' && known.has(node.parent) && node.parent !== node.formKey ? node.parent : '';
    kids.set(key, [...(kids.get(key) ?? []), node]);
  }
  const expanded = new Set<string>();
  const grow = (node: StoryNode): StoryTreeNode => {
    expanded.add(node.formKey);
    return { ...node, children: orderSiblings(kids.get(node.formKey) ?? []).filter(c => !expanded.has(c.formKey)).map(grow) };
  };
  const roots = orderSiblings(kids.get('') ?? []).map(grow);
  const stray: StoryTreeNode[] = [];
  for (const node of nodes) if (!expanded.has(node.formKey)) stray.push(grow(node));
  return [...roots, ...stray];
}

export const lastChild = (nodes: StoryNode[], parent: string): StoryNode | undefined =>
  orderSiblings(nodes.filter(n => n.parent === parent)).at(-1);

export const vanillaWarning = (formKey: string, plugin = ''): string | null => {
  const owner = ownerOf(formKey);
  if (!owner || !isOfficialMaster(owner)) return null;
  const saved = plugin && !isOfficialMaster(plugin) ? ` Changes are saved in ${plugin}.` : '';
  return `This node belongs to ${owner}. Editing it in place changes the Story Manager for the base game and every mod.${saved} Add a new node under it in your own plugin instead.`;
};

export const STORY_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'story-manager',
    title: 'Story Manager',
    body: 'The Story Manager decides when quests start. It is a tree. An event node reacts to a game event such as a kill or a location change, a branch node groups nodes below it, and a quest node starts one or more quests when everything above it allows it.',
    related: ['story-node-conditions'],
  },
  {
    id: 'story-node-order',
    title: 'Parent and previous node',
    body: 'The parent is the node this node sits under. The previous node is the sibling just before it, and that chain sets the order of siblings. New nodes go at the end of their parent.',
    related: ['story-manager'],
  },
  {
    id: 'story-node-conditions',
    title: 'Node conditions',
    body: 'A node only passes the event to its children when its conditions are true. Put cheap checks on branch nodes and specific checks on quest nodes.',
    related: ['story-manager'],
  },
  {
    id: 'story-vanilla-warning',
    title: 'Editing game nodes',
    body: 'Nodes that come from the game files are shared by every mod. Do not change them in place. Add your own node under the one you want to extend, in your own plugin, so the base game stays the same.',
    related: ['story-manager'],
  },
];
