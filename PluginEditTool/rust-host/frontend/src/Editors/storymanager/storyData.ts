import type { Backend } from '../../core/backend';
import { errorText } from '../../core/errors';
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
    const raw = await b.GetRecordsOfType(type, '', 5000, 0);
    const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as unknown;
    const rows = Array.isArray(parsed) ? parsed
      : parsed && typeof parsed === 'object' && Array.isArray((parsed as { rows?: unknown }).rows)
        ? (parsed as { rows: unknown[] }).rows : [];
    const hits = rows.map(entry => {
      const row = (entry && typeof entry === 'object' ? entry : {}) as Record<string, unknown>;
      const formKey = typeof row.FormKey === 'string' ? row.FormKey
        : typeof row.formKey === 'string' ? row.formKey : '';
      const plugin = typeof row.Plugin === 'string' ? row.Plugin
        : typeof row.plugin === 'string' ? row.plugin
          : formKey.slice(formKey.indexOf(':') + 1);
      return { FormKey: formKey, Plugin: plugin };
    }).filter(hit => hit.FormKey !== '' && hit.Plugin !== '');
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
  try {
    if (parent) await b.SetField(plugin, formKey, `${type}\\ParentNode`, parent);
    const previous = nodes.some(n => n.unlinked) ? undefined : lastChild(nodes, parent)?.formKey;
    if (previous) await b.SetField(plugin, formKey, `${type}\\PreviousNode`, previous);
  } catch (e) {
    return { formKey, linkError: errorText(e) };
  }
  return { formKey, linkError: '' };
}
