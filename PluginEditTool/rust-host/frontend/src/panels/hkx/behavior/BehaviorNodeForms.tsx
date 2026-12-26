import { useState } from 'react';
import { SELECTED_EDGE, type HkxAuthoringModel, type HkxBehaviorEdit } from './behaviorAuthoringClient';
import type { FieldOption } from './behaviorEditorModel';

export function FieldForm({ options, onQueue }: { options: FieldOption[]; onQueue: (edit: HkxBehaviorEdit) => void }) {
  const [at, setAt] = useState(0);
  const [text, setText] = useState('');
  const pick = options[Math.min(at, options.length - 1)];
  const number = Number(text);
  const valid = text.trim() !== '' && Number.isFinite(number) && (!pick.whole || Number.isInteger(number));
  return (
    <div className="hkx-tool-body">
      <div className="hkx-field">
        <span className="hkx-field-label">Generator field</span>
        <select aria-label="Generator field" value={Math.min(at, options.length - 1)} onChange={e => setAt(Number(e.target.value))}>
          {options.map((o, i) => <option key={i} value={i}>{o.label}: {o.current ?? 'not sent by this host'}</option>)}
        </select>
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Value</span>
        <input aria-label="Generator field value" value={text} onChange={e => setText(e.target.value)} />
      </div>
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={!valid}
                onClick={() => { onQueue({ kind: 'set_generator_field', flags: pick.flags, index: pick.index, name: pick.name, ...(pick.whole ? { value: number } : { real: number }) }); setText(''); }}>
          Queue field change
        </button>
      </div>
    </div>
  );
}

const SELECTOR_CLASS = 'hkbManualSelectorGenerator';
const wholeNode = (text: string) => text.trim() !== '' && Number.isInteger(Number(text)) && Number(text) >= 0;

export function ChildForm({ model, generator, onQueue }: { model: HkxAuthoringModel; generator: number; onQueue: (edit: HkxBehaviorEdit) => void }) {
  const [text, setText] = useState('');
  const [weight, setWeight] = useState('0.5');
  const [at, setAt] = useState(0);
  const blenderAt = model.blenders.findIndex(b => b.node === generator);
  const blender = model.blenders[blenderAt];
  const selector = model.nodes[generator]?.class_name === SELECTOR_CLASS;
  const rows: Array<{ row: number; label: string }> = blender
    ? model.blend_children.slice(blender.first_child, blender.first_child + blender.child_count)
        .map((c, pos) => ({ row: blender.first_child + pos, label: `child ${pos}: generator node ${c.generator_node}` }))
    : selector
      ? model.edges.flatMap((e, row) => (e.parent === generator && e.role === SELECTED_EDGE ? [{ row, label: `slot ${e.slot}: generator node ${e.child}` }] : []))
      : [];
  const pick = Math.min(at, rows.length - 1);
  const weightValue = Number(weight);
  const canAdd = wholeNode(text) && (!blender || (weight.trim() !== '' && Number.isFinite(weightValue)));
  const noun = selector ? 'selector' : 'blend';
  return (
    <div className="hkx-tool-body">
      {blender || selector ? (
        <>
          <div className="hkx-field-row">
            <div className="hkx-field">
              <span className="hkx-field-label">New {noun} child node</span>
              <input aria-label={`New ${noun} child node`} value={text} onChange={e => setText(e.target.value)} />
            </div>
            {blender ? (
              <div className="hkx-field">
                <span className="hkx-field-label">Child weight</span>
                <input aria-label="New blend child weight" value={weight} onChange={e => setWeight(e.target.value)} />
              </div>
            ) : null}
          </div>
          <div className="hkx-action-row">
            <button className="sidebar-action-btn" disabled={!canAdd}
                    onClick={() => {
                      onQueue(blender ? { kind: 'add_blend_child', index: blenderAt, node: Number(text), real: weightValue }
                                      : { kind: 'add_selector_child', node: generator, value: Number(text) });
                      setText('');
                    }}>
              Add {noun} child
            </button>
          </div>
          <div className="hkx-field">
            <span className="hkx-field-label">Child to remove</span>
            <select aria-label={`${selector ? 'Selector' : 'Blend'} child to remove`} value={Math.max(pick, 0)} onChange={e => setAt(Number(e.target.value))}>
              {rows.map((r, i) => <option key={r.row} value={i}>{r.label}</option>)}
            </select>
          </div>
          <div className="hkx-action-row">
            <button className="sidebar-action-btn" disabled={rows.length === 0}
                    onClick={() => onQueue(blender ? { kind: 'remove_blend_child', index: rows[pick].row } : { kind: 'remove_selector_child', index: rows[pick].row })}>
              Remove {noun} child
            </button>
          </div>
        </>
      ) : null}
      {generator !== model.root_node ? (
        <>
          <div className="hkx-action-row">
            <button className="sidebar-action-btn" onClick={() => onQueue({ kind: 'remove_subtree', node: generator })}>Remove subtree</button>
          </div>
          <span className="hkx-tool-note">Applies on save and renumbers nodes, so edits queued after it need a fresh read; refused while anything still points at the node.</span>
        </>
      ) : null}
    </div>
  );
}

export function ClipForm({ animation, onQueue }: { animation: string; onQueue: (name: string) => void }) {
  const [text, setText] = useState(animation);
  return (
    <div className="hkx-tool-body">
      <div className="hkx-field">
        <span className="hkx-field-label">Clip animation</span>
        <input aria-label="Clip animation" value={text} onChange={e => setText(e.target.value)} />
      </div>
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={!text.trim() || text === animation} onClick={() => onQueue(text.trim())}>
          Queue animation change
        </button>
      </div>
    </div>
  );
}
