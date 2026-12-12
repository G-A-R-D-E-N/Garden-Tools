import { useCallback, useEffect, useRef, useState } from 'react';
import { getBackend } from '../core/backend';
import { errorText } from '../core/errors';
import ConditionsEditor from '../panels/record/ConditionsEditor';
import type { PickedRecord } from '../panels/record/RecordPicker';
import { friendlyError } from './friendlyErrors';
import { SCREEN_TOPICS } from './help/helpContent';
import RecordEditorScreen from './record/RecordEditorScreen';
import RecordForm from './record/RecordForm';
import { fieldOf, isOfficialMaster, ownerOf } from './record/recordModel';
import { useEditablePlugins, useRecordEditor } from './record/useRecordEditor';
import { useReadOnly } from './readOnlyContext';
import { NODE_REFS, STORY_HINTS, STORY_SECTIONS, addNode, loadNodes } from './storymanager/storyData';
import {
  NODE_NAMES, NODE_TYPES, buildTree, vanillaWarning, type NodeType, type StoryNode, type StoryTreeNode,
} from './storymanager/storyModel';

function Tree({ nodes, selected, onSelect }: { nodes: StoryTreeNode[]; selected: string; onSelect: (n: StoryNode) => void }) {
  return (
    <ul className="rec-node-tree">
      {nodes.map(node => (
        <li key={node.formKey}>
          <button type="button" className="rec-node" aria-current={node.formKey === selected} onClick={() => onSelect(node)}>
            <span className="rec-badge">{node.type}</span>
            <span>{node.editorId || node.formKey}</span>
            {isOfficialMaster(ownerOf(node.formKey)) && <span className="rec-badge" title="From the game files">game</span>}
          </button>
          {node.children.length > 0 && <Tree nodes={node.children} selected={selected} onSelect={onSelect} />}
        </li>
      ))}
    </ul>
  );
}

function NewNodeBar({ nodes, parent, onCreated }: { nodes: StoryNode[]; parent: StoryNode | null; onCreated: (n: PickedRecord) => void }) {
  const { plugins, plugin, setPlugin } = useEditablePlugins();
  const [type, setType] = useState<NodeType>('SMQN');
  const [editorId, setEditorId] = useState('');
  const [error, setError] = useState('');
  const create = async () => {
    const b = getBackend();
    if (!b) return;
    try {
      const formKey = await addNode(b, plugin, type, editorId.trim(), parent?.formKey ?? '', nodes);
      setError('');
      setEditorId('');
      onCreated({ formKey, plugin });
    } catch (e) { setError(friendlyError(errorText(e)).text); }
  };
  return (
    <div className="rec-new" role="group" aria-label="Add node">
      <p className="rec-muted">{parent ? `New node goes under ${parent.editorId || parent.formKey}.` : 'New node goes at the top of the tree.'}</p>
      <select aria-label="Node type" value={type} onChange={e => setType(e.target.value as NodeType)}>
        {NODE_TYPES.map(t => <option key={t} value={t}>{NODE_NAMES[t]}</option>)}
      </select>
      <input aria-label="New node editor ID" placeholder="Editor ID" value={editorId} onChange={e => setEditorId(e.target.value)} />
      <select aria-label="Create in plugin" value={plugin} onChange={e => setPlugin(e.target.value)}>
        {plugins.map(p => <option key={p} value={p}>{p}</option>)}
      </select>
      <button type="button" className="sidebar-action-btn" disabled={!plugin || editorId.trim() === ''} onClick={() => void create()}>
        Add node
      </button>
      {plugins.length === 0 && <p className="rec-muted">Load or create an editable plugin to add nodes.</p>}
      {error && <p className="rec-error" role="alert">{error}</p>}
    </div>
  );
}

function NodeEditor({ rec, onChanged }: { rec: PickedRecord; onChanged: () => void }) {
  const editor = useRecordEditor(rec.plugin, rec.formKey);
  const readOnly = useReadOnly();
  const [conditions, setConditions] = useState(false);
  const warning = vanillaWarning(rec.formKey);
  const link = editor.snap ? `${fieldOf(editor.snap, 'ParentNode')?.value}|${fieldOf(editor.snap, 'PreviousNode')?.value}|${editor.snap.editorId}` : '';
  const first = useRef(true);
  const notify = useRef(onChanged);
  useEffect(() => { notify.current = onChanged; });
  useEffect(() => {
    if (first.current) { first.current = false; return; }
    notify.current();
  }, [link]);
  const extra = {
    node: (
      <>
        {warning && <p className="rec-warning" role="alert">{warning}</p>}
        <p><button type="button" className="sidebar-action-btn" disabled={readOnly} onClick={() => setConditions(true)}>Conditions</button></p>
      </>
    ),
  };
  const sections = editor.snap?.type === 'SMQN' ? STORY_SECTIONS : STORY_SECTIONS.filter(s => s.id !== 'quests');
  return (
    <>
      <RecordForm editor={editor} sections={sections} hints={STORY_HINTS} extra={extra} idPrefix="story" />
      {conditions && (
        <ConditionsEditor plugin={rec.plugin} record={rec.formKey} path="Conditions" label={editor.snap?.editorId || rec.formKey}
          onClose={() => { setConditions(false); void editor.reload(); }} />
      )}
    </>
  );
}

export default function StoryManagerEditor({ onBack }: { onBack: () => void }) {
  const [nodes, setNodes] = useState<StoryNode[]>([]);
  const [error, setError] = useState('');
  const [selected, setSelected] = useState<PickedRecord | null>(null);
  const refresh = useCallback(async () => {
    const b = getBackend();
    if (!b) { setError('No backend bridge.'); return; }
    try { setNodes(await loadNodes(b)); setError(''); } catch (e) { setError(friendlyError(errorText(e)).text); }
  }, []);
  useEffect(() => { void Promise.resolve().then(refresh); }, [refresh]);
  const parent = nodes.find(n => n.formKey === selected?.formKey) ?? null;
  const side = (
    <div className="rec-side">
      {error && <p className="rec-error" role="alert">{error}</p>}
      {nodes.length === 0 && !error && <p className="rec-muted">No Story Manager nodes are loaded.</p>}
      <Tree nodes={buildTree(nodes)} selected={selected?.formKey ?? ''} onSelect={n => setSelected({ formKey: n.formKey, plugin: n.plugin })} />
      <NewNodeBar nodes={nodes} parent={parent}
        onCreated={rec => { setSelected(rec); void refresh(); }} />
    </div>
  );
  return (
    <RecordEditorScreen id="story-editor" title="Story Manager" noun="node" refTypes={NODE_REFS} picker={false}
      purpose="Pick a node in the tree to edit it, or add a new node under it. Edit your own nodes; do not change game nodes in place."
      helpTopics={SCREEN_TOPICS.story} onBack={onBack} record={selected} onRecord={setSelected} side={side}>
      {rec => <NodeEditor rec={rec} onChanged={() => void refresh()} />}
    </RecordEditorScreen>
  );
}
