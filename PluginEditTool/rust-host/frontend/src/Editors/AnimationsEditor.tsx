import { useCallback, useEffect, useState } from 'react';
import { getBackend } from '../core/backend';
import { errorText } from '../core/errors';
import ConditionsEditor from '../panels/record/ConditionsEditor';
import type { PickedRecord } from '../panels/record/RecordPicker';
import { friendlyError } from './friendlyErrors';
import { SCREEN_TOPICS } from './help/helpContent';
import RecordEditorScreen from './record/RecordEditorScreen';
import RecordForm from './record/RecordForm';
import { isOfficialMaster, ownerOf } from './record/recordModel';
import { useEditablePlugins, useRecordEditor } from './record/useRecordEditor';
import { useReadOnly } from './readOnlyContext';
import IdlePreview from './animation/IdlePreviewPanel';
import {
  IDLE_HINTS, IDLE_REFS, IDLE_SECTIONS, loadIdleTree, movesFor, type IdleMove, type IdleMoves, type IdleTree,
} from './animation/animationData';

const EMPTY: IdleTree = { nodes: new Map(), roots: [] };
const NONE: ReadonlySet<string> = new Set();

// Invariant: a node already on the path from the root is drawn without its children, so a parent-link cycle ends after one turn.
function Branch({ tree, keys, above = NONE, selected, open, onToggle, onSelect }: {
  tree: IdleTree;
  keys: string[];
  above?: ReadonlySet<string>;
  selected: string;
  open: Set<string>;
  onToggle: (key: string) => void;
  onSelect: (key: string) => void;
}) {
  return (
    <ul className="rec-node-tree">
      {keys.map(key => {
        const node = tree.nodes.get(key);
        if (!node) return null;
        const loops = above.has(key);
        const children = loops ? [] : node.children;
        const expanded = open.has(key);
        return (
          <li key={key}>
            <span className="rec-node-row">
              {children.length > 0
                ? <button type="button" className="rec-node-toggle" aria-expanded={expanded}
                    aria-label={`${expanded ? 'Collapse' : 'Expand'} ${node.editorId || key}`} onClick={() => onToggle(key)}>{expanded ? '−' : '+'}</button>
                : <span className="rec-node-toggle" aria-hidden="true" />}
              <button type="button" className="rec-node" aria-current={key === selected} onClick={() => onSelect(key)}>
                <span className="rec-badge">{node.type === 'AACT' ? 'action' : 'idle'}</span>
                <span>{node.editorId || key}</span>
                {node.conditions > 0 && <span className="rec-badge" title="Conditions that decide whether it plays">{node.conditions} if</span>}
                {loops && <span className="rec-badge" title="This idle is its own ancestor through the parent links">loops back</span>}
                {node.malformed && <span className="rec-badge" title="This idle could not be read in full">broken</span>}
                {isOfficialMaster(ownerOf(key)) && <span className="rec-badge" title="From the game files">game</span>}
              </button>
            </span>
            {expanded && children.length > 0 && (
              <Branch tree={tree} keys={children} above={new Set([...above, key])} selected={selected} open={open} onToggle={onToggle} onSelect={onSelect} />
            )}
          </li>
        );
      })}
    </ul>
  );
}

function MoveBar({ moves, busy, onMove }: { moves: IdleMoves; busy: boolean; onMove: (move: IdleMove, plugin: string) => void }) {
  const { plugins, plugin, setPlugin } = useEditablePlugins();
  const readOnly = useReadOnly();
  const off = readOnly || busy || !plugin;
  const button = (label: string, move: IdleMove | undefined) => (
    <button type="button" className="sidebar-action-btn" disabled={off || !move} onClick={() => move && onMove(move, plugin)}>{label}</button>
  );
  return (
    <div className="rec-new" role="group" aria-label="Move idle">
      {button('Move up', moves.up)}
      {button('Move down', moves.down)}
      {button('Into the idle above', moves.indent)}
      {button('Out to the parent level', moves.outdent)}
      <select aria-label="Write moves to plugin" value={plugin} onChange={e => setPlugin(e.target.value)}>
        {plugins.map(p => <option key={p} value={p}>{p}</option>)}
      </select>
      {plugins.length === 0 && <p className="rec-muted">Load or create an editable plugin to move idles.</p>}
    </div>
  );
}

function IdleEditor({ rec }: { rec: PickedRecord }) {
  const editor = useRecordEditor(rec.plugin, rec.formKey);
  const readOnly = useReadOnly();
  const [conditions, setConditions] = useState(false);
  const field = (base: string) => editor.snap?.fields.find(f => f.base === base)?.value ?? '';
  const extra = {
    idle: (
      <>
        <p><button type="button" className="sidebar-action-btn" disabled={readOnly} onClick={() => setConditions(true)}>Conditions</button></p>
        <IdlePreview behaviorGraph={field('BehaviorGraph')} animationEvent={field('AnimationEvent')} animationFile={field('AnimationFile')} />
      </>
    ),
  };
  return (
    <>
      <RecordForm editor={editor} sections={IDLE_SECTIONS} hints={IDLE_HINTS} extra={extra} idPrefix="idle" />
      {conditions && (
        <ConditionsEditor plugin={rec.plugin} record={rec.formKey} path="Conditions" label={editor.snap?.editorId || rec.formKey}
          onClose={() => { setConditions(false); void editor.reload(); }} />
      )}
    </>
  );
}

function readMoveReply(reply: string): { changed?: unknown; overridesCreated?: unknown } {
  try {
    return (JSON.parse(reply) ?? {}) as { changed?: unknown; overridesCreated?: unknown };
  } catch {
    return {};
  }
}

function moveNote(reply: string, plugin: string): string {
  const { changed, overridesCreated } = readMoveReply(reply);
  if (!Array.isArray(changed) || !Array.isArray(overridesCreated)) {
    return 'The move reply could not be read. Check the tree to see what changed.';
  }
  if (changed.length === 0) return 'The idle is already there.';
  const made = overridesCreated.length;
  return `Moved. ${changed.length} idle${changed.length === 1 ? '' : 's'} changed in ${plugin}${made > 0 ? `, ${made} of them new overrides` : ''}.`;
}

export default function AnimationsEditor({ onBack }: { onBack: () => void }) {
  const [tree, setTree] = useState<IdleTree>(EMPTY);
  const [error, setError] = useState('');
  const [note, setNote] = useState('');
  const [busy, setBusy] = useState(false);
  const [open, setOpen] = useState<Set<string>>(new Set());
  const [selected, setSelected] = useState<PickedRecord | null>(null);
  const refresh = useCallback(async () => {
    const b = getBackend();
    if (!b) { setError('No backend bridge.'); return null; }
    try {
      const next = await loadIdleTree(b);
      setTree(next);
      setError('');
      return next;
    } catch (e) {
      setError(friendlyError(errorText(e)).text);
      return null;
    }
  }, []);
  useEffect(() => { void Promise.resolve().then(refresh); }, [refresh]);
  const current = selected ? tree.nodes.get(selected.formKey) : undefined;
  const pick = (key: string) => {
    const node = tree.nodes.get(key);
    if (node) setSelected({ formKey: key, plugin: node.plugin });
  };
  const toggle = (key: string) => setOpen(prev => {
    const next = new Set(prev);
    if (next.has(key)) next.delete(key); else next.add(key);
    return next;
  });
  const move = async (target: IdleMove, plugin: string) => {
    const b = getBackend();
    if (!b || !current || !plugin) return;
    setBusy(true);
    try {
      setNote(moveNote(await b.MoveIdle(plugin, current.formKey, target.parent, target.previous), plugin));
      setError('');
      if (target.parent) setOpen(prev => new Set(prev).add(target.parent));
      const next = await refresh();
      const moved = next?.nodes.get(current.formKey);
      if (moved) setSelected(prev => (prev?.formKey === moved.formKey ? { formKey: moved.formKey, plugin: moved.plugin } : prev));
    } catch (e) {
      setNote('');
      setError(friendlyError(errorText(e)).text);
    } finally {
      setBusy(false);
    }
  };
  const side = (
    <div className="rec-side">
      {error && <p className="rec-error" role="alert">{error}</p>}
      {note && <p className="rec-muted" role="status">{note}</p>}
      {tree.nodes.size === 0 && !error && <p className="rec-muted">No idle animations are loaded.</p>}
      <Branch tree={tree} keys={tree.roots} selected={selected?.formKey ?? ''} open={open} onToggle={toggle} onSelect={pick} />
      {current?.type === 'IDLE' && <MoveBar moves={movesFor(tree, current.formKey)} busy={busy} onMove={(m, p) => void move(m, p)} />}
    </div>
  );
  return (
    <RecordEditorScreen id="animations-editor" title="Idle animations" noun="idle" refTypes={IDLE_REFS} picker={false}
      purpose="Open an action to see the idles under it, in the order the game checks them. Pick an idle to edit its files, timing and conditions, or move it in the tree."
      helpTopics={SCREEN_TOPICS.animation} onBack={onBack} record={selected} onRecord={setSelected} side={side}>
      {rec => tree.nodes.get(rec.formKey)?.type === 'AACT'
        ? <p className="editor-empty">This is an action. The game sends it, then plays the first idle under it whose conditions pass.</p>
        : <IdleEditor rec={rec} />}
    </RecordEditorScreen>
  );
}
