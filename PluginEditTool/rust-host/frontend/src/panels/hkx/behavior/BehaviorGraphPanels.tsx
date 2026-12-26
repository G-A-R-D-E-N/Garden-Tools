import BlueprintCanvas from '../../../Blueprint/BlueprintCanvas';
import type { BpDiagnostic } from '../../../Blueprint/graphModel';
import type { HkxAuthoringModel } from './behaviorAuthoringClient';
import { fieldOptions, pickedGeneratorOf, type BehaviorDrafts, type BindingOwner, type PatchDrafts, type QueueEdit } from './behaviorEditorModel';
import type { generatorToBlueprint } from './behaviorGeneratorCanvas';
import { ChildForm, ClipForm, FieldForm } from './BehaviorNodeForms';
import type { useGeneratorCanvas } from './useBehaviorCanvases';

const NO_PINS = new Map<string, BpDiagnostic[]>();

export function GeneratorSection({ model, root, blueprint, canvas, queue }: {
  model: HkxAuthoringModel; root: number; blueprint: ReturnType<typeof generatorToBlueprint>;
  canvas: ReturnType<typeof useGeneratorCanvas>; queue: QueueEdit;
}) {
  const { generators } = canvas;
  const pickedGenerator = pickedGeneratorOf(generators.selection.nodes[0]);
  const clipAt = pickedGenerator !== null ? model.clips.findIndex(c => c.node === pickedGenerator) : -1;
  const blender = pickedGenerator !== null ? model.blenders.find(b => b.node === pickedGenerator) : undefined;
  const fields = fieldOptions(model, pickedGenerator);
  const blenderWeights = blender
    ? model.blend_children.slice(blender.first_child, blender.first_child + blender.child_count).map(c => Number(c.weight.toFixed(3))).join(', ')
    : '';
  return (
    <>
      <p className="hkx-tool-note">
        Generators below {model.nodes[root]?.name || model.nodes[root]?.class_name || `node ${root}`}
        {' '}({blueprint.shown} shown{blueprint.truncated ? ', more not drawn' : ''}); read only
      </p>
      <div style={{ height: 300, position: 'relative' }}>
        <BlueprintCanvas doc={generators.doc} defs={blueprint.defs} selection={generators.selection}
                         diagByNode={NO_PINS} diagByPin={NO_PINS} dispatch={canvas.intercept} onRequestNode={() => undefined} />
      </div>
      {clipAt >= 0 ? (
        <ClipForm key={`${clipAt}:${model.clips[clipAt].animation}`} animation={model.clips[clipAt].animation}
                  onQueue={name => queue({ kind: 'set_clip_animation', index: clipAt, name })} />
      ) : null}
      {blenderWeights ? <p className="hkx-status">Blend child weights: {blenderWeights}</p> : null}
      {fields.length > 0 ? <FieldForm key={pickedGenerator} options={fields} onQueue={queue} /> : null}
      {pickedGenerator !== null ? <ChildForm key={`child:${pickedGenerator}`} model={model} generator={pickedGenerator} onQueue={queue} /> : null}
    </>
  );
}

export function BindingsSection({ model, owner, drafts, patch, queue }: {
  model: HkxAuthoringModel; owner: BindingOwner; drafts: BehaviorDrafts; patch: PatchDrafts; queue: QueueEdit;
}) {
  const rows = model.bindings.flatMap((b, at) => (b.owner_kind === owner.kind && b.owner_index === owner.index ? [{ b, at }] : []));
  return (
    <>
      <ul className="hkx-list" role="list" aria-label="Bindings of the selection">
        {rows.map(({ b, at }) => (
          <li key={at}>
            {b.member_path}{' '}
            {b.binding_type === 0 ? (
              <select aria-label={`Variable of binding ${at}`} value={b.variable_index}
                      onChange={e => queue({ kind: 'set_binding', index: at, value: Number(e.target.value) })}>
                {b.variable_index < 0 || b.variable_index >= model.variables.length
                  ? <option value={b.variable_index}>{b.variable_index}: outside the table</option> : null}
                {model.variables.map((v, i) => <option key={i} value={i}>{i}: {v.name}</option>)}
              </select>
            ) : <span>character property {b.variable_index}</span>}
            <button className="sidebar-action-btn" onClick={() => queue({ kind: 'remove_binding', index: at })}>
              Remove binding {at}
            </button>
          </li>
        ))}
      </ul>
      {rows.length > 0 && model.variables.length > 0 ? (
        <div className="hkx-tool-body">
          <div className="hkx-field">
            <span className="hkx-field-label">New binding path</span>
            <input aria-label="New binding path" value={drafts.newBindingPath} onChange={e => patch({ newBindingPath: e.target.value })} />
          </div>
          <div className="hkx-field">
            <span className="hkx-field-label">Binding variable</span>
            <select aria-label="New binding variable" value={drafts.newBindingVariable}
                    onChange={e => patch({ newBindingVariable: Number(e.target.value) })}>
              {model.variables.map((v, i) => <option key={i} value={i}>{i}: {v.name}</option>)}
            </select>
          </div>
          <div className="hkx-action-row">
            <button className="sidebar-action-btn" disabled={!drafts.newBindingPath.trim()}
                    onClick={() => {
                      queue({ kind: 'add_binding', index: owner.index, flags: owner.kind, name: drafts.newBindingPath.trim(), value: drafts.newBindingVariable });
                      patch({ newBindingPath: '' });
                    }}>
              Add binding
            </button>
          </div>
        </div>
      ) : null}
    </>
  );
}
