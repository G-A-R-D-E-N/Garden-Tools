import type { Backend } from '../../core/backend';
import { createdKey, oneOf, type Hints, type Section } from '../record/recordModel';
import { NODE_TYPES, lastChild, parseGrid, type NodeType, type StoryNode } from './storyModel';

export const NODE_REFS = NODE_TYPES.join(',');

export const STORY_SECTIONS: Section[] = [
  { id: 'node', title: 'Node', match: oneOf('EDID', 'Flags', 'Type', 'MaxConcurrentQuests', 'NumQuestsToRun', 'HoursUntilReset', 'ParentNode', 'PreviousNode') },
  { id: 'quests', title: 'Quests', hint: 'The quests this node starts, in order.', match: oneOf('Quests') },
];

export const STORY_HINTS: Hints = {
  ParentNode: { refTypes: NODE_REFS, label: 'Parent node' },
  PreviousNode: { refTypes: NODE_REFS, label: 'Previous node' },
  Quests: { list: true, refTypes: 'QUST', label: 'Quest list' },
  MaxConcurrentQuests: { label: 'Max concurrent quests' },
};

export async function loadNodes(b: Backend): Promise<StoryNode[]> {
  const out: StoryNode[] = [];
  for (const type of NODE_TYPES) {
    const hits = JSON.parse(await b.GetRecordsOfType(type, '', 5000, 0)) as { FormKey: string; Plugin: string }[];
    for (const plugin of new Set(hits.map(h => h.Plugin))) {
      const wanted = new Set(hits.filter(h => h.Plugin === plugin).map(h => h.FormKey));
      out.push(...parseGrid(await b.GetRecordsGrid(plugin, type, 5000, 0), type, plugin).filter(n => wanted.has(n.formKey)));
    }
  }
  return out;
}

export async function addNode(b: Backend, plugin: string, type: NodeType, editorId: string, parent: string, nodes: StoryNode[]) {
  const formKey = createdKey(await b.CreateRecord(plugin, type, { schema: true, editorId }));
  if (!formKey) throw new Error('The game did not confirm that the node was made.');
  if (parent) await b.SetField(plugin, formKey, `${type}\\ParentNode`, parent);
  const previous = lastChild(nodes, parent)?.formKey;
  if (previous) await b.SetField(plugin, formKey, `${type}\\PreviousNode`, previous);
  return formKey;
}
