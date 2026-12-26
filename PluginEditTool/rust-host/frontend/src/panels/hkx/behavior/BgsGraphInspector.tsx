import { Play, Plus, Trash2 } from 'lucide-react';
import {
  BLEND_CHILD_OWNER,
  BLENDER_OWNER,
  CLIP_OWNER,
  type HkxAuthoringModel,
  type HkxBehaviorEdit,
} from './behaviorAuthoringClient';
import { parseStrictNumber } from './bgsGraphLayout';

const CLIP_MODES = [
  { value: 0, label: '0 · Single Play' },
  { value: 1, label: '1 · Looping' },
  { value: 2, label: '2 · User Controlled' },
  { value: 3, label: '3 · Ping Pong' },
];

export interface BgsGraphInspectorProps {
  model: HkxAuthoringModel;
  activeNodeIndex: number | null;
  fieldError: string;
  setFieldError: (msg: string) => void;
  setFieldDrafts: React.Dispatch<React.SetStateAction<Record<string, string>>>;
  draftOf: (key: string, fallback: string | number | undefined) => string;
  commitNumericField: (flags: number, index: number, name: string, raw: string, whole?: boolean) => void;
  onQueueEdit: (edit: HkxBehaviorEdit) => void;
  onPreviewClip?: (clipIndex: number) => void;
  bindingOwner: { kind: number; index: number } | null;
  ownerBindings: Array<{ b: HkxAuthoringModel['bindings'][number]; at: number }>;
  newBindPath: string;
  setNewBindPath: (val: string) => void;
  newBindVar: number;
  setNewBindVar: (val: number) => void;
}

type FieldProps = Pick<BgsGraphInspectorProps, 'setFieldDrafts' | 'draftOf' | 'commitNumericField'>;

function ClipFields({ clip, clipIndex, setFieldDrafts, draftOf, commitNumericField, onQueueEdit, onPreviewClip }: FieldProps & {
  clip: HkxAuthoringModel['clips'][number]; clipIndex: number; onQueueEdit: (edit: HkxBehaviorEdit) => void;
  onPreviewClip?: (clipIndex: number) => void;
}) {
  return (
    <>
      <div className="bgs-prop-row">
        <span>animationName</span>
        <input
          aria-label="Clip animationName"
          value={draftOf('animation', clip.animation)}
          onChange={e => setFieldDrafts(d => ({ ...d, animation: e.target.value }))}
          onBlur={e => {
            const val = e.target.value.trim();
            if (val && val !== clip.animation) onQueueEdit({ kind: 'set_clip_animation', index: clipIndex, name: val });
          }}
        />
      </div>
      <div className="bgs-prop-row">
        <span>playbackSpeed</span>
        <input
          aria-label="Clip playbackSpeed"
          value={draftOf('playbackSpeed', clip.playback_speed)}
          onChange={e => setFieldDrafts(d => ({ ...d, playbackSpeed: e.target.value }))}
          onBlur={e => commitNumericField(CLIP_OWNER, clipIndex, 'playbackSpeed', e.target.value)}
        />
      </div>
      <div className="bgs-prop-row">
        <span>startTime</span>
        <input
          aria-label="Clip startTime"
          value={draftOf('startTime', clip.start_time)}
          onChange={e => setFieldDrafts(d => ({ ...d, startTime: e.target.value }))}
          onBlur={e => commitNumericField(CLIP_OWNER, clipIndex, 'startTime', e.target.value)}
        />
      </div>
      <div className="bgs-prop-row">
        <span>cropStart</span>
        <input
          aria-label="Clip cropStart"
          value={draftOf('cropStart', clip.crop_start)}
          onChange={e => setFieldDrafts(d => ({ ...d, cropStart: e.target.value }))}
          onBlur={e => commitNumericField(CLIP_OWNER, clipIndex, 'cropStartAmountLocalTime', e.target.value)}
        />
      </div>
      <div className="bgs-prop-row">
        <span>cropEnd</span>
        <input
          aria-label="Clip cropEnd"
          value={draftOf('cropEnd', clip.crop_end)}
          onChange={e => setFieldDrafts(d => ({ ...d, cropEnd: e.target.value }))}
          onBlur={e => commitNumericField(CLIP_OWNER, clipIndex, 'cropEndAmountLocalTime', e.target.value)}
        />
      </div>
      <div className="bgs-prop-row">
        <span>mode</span>
        <select
          aria-label="Clip mode"
          value={clip.mode}
          onChange={e => commitNumericField(CLIP_OWNER, clipIndex, 'mode', e.target.value, true)}
        >
          {CLIP_MODES.map(m => <option key={m.value} value={m.value}>{m.label}</option>)}
        </select>
      </div>
      <div className="bgs-prop-row">
        <span>flags</span>
        <input
          aria-label="Clip flags"
          value={draftOf('flags', clip.flags)}
          onChange={e => setFieldDrafts(d => ({ ...d, flags: e.target.value }))}
          onBlur={e => commitNumericField(CLIP_OWNER, clipIndex, 'flags', e.target.value, true)}
        />
      </div>
      {onPreviewClip && (
        <button className="papyrus-run" onClick={() => onPreviewClip(clipIndex)}>
          <Play size={13} /> Preview in 3D Viewport
        </button>
      )}
    </>
  );
}

function BlenderFields({ model, blender, blenderIndex, setFieldDrafts, draftOf, commitNumericField }: FieldProps & {
  model: HkxAuthoringModel; blender: HkxAuthoringModel['blenders'][number]; blenderIndex: number;
}) {
  return (
    <>
      <div className="bgs-prop-row">
        <span>blendParameter</span>
        <input
          aria-label="Blender blendParameter"
          value={draftOf('blendParameter', blender.blend_parameter)}
          onChange={e => setFieldDrafts(d => ({ ...d, blendParameter: e.target.value }))}
          onBlur={e => commitNumericField(BLENDER_OWNER, blenderIndex, 'blendParameter', e.target.value)}
        />
      </div>
      <div className="bgs-prop-row">
        <span>minCyclic</span>
        <input
          aria-label="Blender minCyclicBlendParameter"
          value={draftOf('minCyclic', blender.min_cyclic_blend_parameter)}
          onChange={e => setFieldDrafts(d => ({ ...d, minCyclic: e.target.value }))}
          onBlur={e => commitNumericField(BLENDER_OWNER, blenderIndex, 'minCyclicBlendParameter', e.target.value)}
        />
      </div>
      <div className="bgs-prop-row">
        <span>maxCyclic</span>
        <input
          aria-label="Blender maxCyclicBlendParameter"
          value={draftOf('maxCyclic', blender.max_cyclic_blend_parameter)}
          onChange={e => setFieldDrafts(d => ({ ...d, maxCyclic: e.target.value }))}
          onBlur={e => commitNumericField(BLENDER_OWNER, blenderIndex, 'maxCyclicBlendParameter', e.target.value)}
        />
      </div>
      {model.blend_children.slice(blender.first_child, blender.first_child + blender.child_count).map((c, offset) => {
        const rowIdx = blender.first_child + offset;
        return (
          <div key={rowIdx} className="bgs-prop-row">
            <span>child {offset} weight</span>
            <input
              aria-label={`Blend child ${offset} weight`}
              value={draftOf(`cw_${rowIdx}`, c.weight)}
              onChange={e => setFieldDrafts(d => ({ ...d, [`cw_${rowIdx}`]: e.target.value }))}
              onBlur={e => commitNumericField(BLEND_CHILD_OWNER, rowIdx, 'weight', e.target.value)}
            />
          </div>
        );
      })}
    </>
  );
}

function MachineFields({ machine, machineIndex, setFieldDrafts, draftOf, setFieldError, onQueueEdit }: {
  machine: HkxAuthoringModel['state_machines'][number]; machineIndex: number;
} & Pick<BgsGraphInspectorProps, 'setFieldDrafts' | 'draftOf' | 'setFieldError' | 'onQueueEdit'>) {
  return (
    <>
      <div className="bgs-prop-row">
        <span>startStateId</span>
        <input
          aria-label="StateMachine startStateId"
          value={draftOf('startState', machine.start_state_id)}
          onChange={e => setFieldDrafts(d => ({ ...d, startState: e.target.value }))}
          onBlur={e => {
            const parsed = parseStrictNumber(e.target.value, true);
            if (!parsed.ok) { setFieldError(parsed.reason); return; }
            setFieldError('');
            onQueueEdit({ kind: 'set_start_state', state_machine: machineIndex, value: parsed.value });
          }}
        />
      </div>
      <div className="nif-geo-info">{machine.state_count} state(s) in this state machine</div>
    </>
  );
}

function BindingSection({ model, bindingOwner, ownerBindings, newBindPath, setNewBindPath, newBindVar, setNewBindVar, onQueueEdit }:
    Pick<BgsGraphInspectorProps, 'model' | 'ownerBindings' | 'newBindPath' | 'setNewBindPath' | 'newBindVar' | 'setNewBindVar' | 'onQueueEdit'>
    & { bindingOwner: NonNullable<BgsGraphInspectorProps['bindingOwner']> }) {
  return (
      <div className="bgs-inspector-section">
        <div className="bgs-section-title">Variable Binding</div>
        {ownerBindings.length === 0 ? (
          <div className="nif-geo-info">No variable bindings on this node.</div>
        ) : (
          ownerBindings.map(({ b, at }) => (
            <div key={at} className="bgs-symbol-row">
              <span style={{ flex: 1, overflow: 'hidden', textOverflow: 'ellipsis' }}>{b.member_path}</span>
              <select
                aria-label={`Bound variable ${at}`}
                value={b.variable_index}
                onChange={e => onQueueEdit({ kind: 'set_binding', index: at, value: Number(e.target.value) })}
              >
                {model.variables.map((v, i) => <option key={i} value={i}>{i}: {v.name}</option>)}
              </select>
              <button className="sidebar-action-btn" title="Remove binding" onClick={() => onQueueEdit({ kind: 'remove_binding', index: at })}>
                <Trash2 size={12} />
              </button>
            </div>
          ))
        )}
        {model.variables.length > 0 && (
          <>
            <div className="bgs-prop-row">
              <span>Member path</span>
              <input
                aria-label="Binding member path"
                value={newBindPath}
                onChange={e => setNewBindPath(e.target.value)}
                placeholder="e.g. blendParameter"
              />
            </div>
            <div className="bgs-prop-row">
              <span>Variable</span>
              <select
                aria-label="Binding target variable"
                value={newBindVar}
                onChange={e => setNewBindVar(Number(e.target.value))}
              >
                {model.variables.map((v, i) => <option key={i} value={i}>{i}: {v.name}</option>)}
              </select>
            </div>
            <button
              className="sidebar-action-btn"
              disabled={!newBindPath.trim()}
              onClick={() => {
                onQueueEdit({
                  kind: 'add_binding',
                  index: bindingOwner.index,
                  flags: bindingOwner.kind,
                  name: newBindPath.trim(),
                  value: newBindVar,
                });
                setNewBindPath('');
              }}
            >
              <Plus size={12} /> Bind
            </button>
          </>
        )}
      </div>
  );
}

export function BgsGraphInspector({
  model,
  activeNodeIndex,
  fieldError,
  setFieldError,
  setFieldDrafts,
  draftOf,
  commitNumericField,
  onQueueEdit,
  onPreviewClip,
  bindingOwner,
  ownerBindings,
  newBindPath,
  setNewBindPath,
  newBindVar,
  setNewBindVar,
}: BgsGraphInspectorProps) {
  const clipIndex = activeNodeIndex !== null ? model.clips.findIndex(c => c.node === activeNodeIndex) : -1;
  const clip = clipIndex >= 0 ? model.clips[clipIndex] : null;
  const blenderIndex = activeNodeIndex !== null ? model.blenders.findIndex(b => b.node === activeNodeIndex) : -1;
  const blender = blenderIndex >= 0 ? model.blenders[blenderIndex] : null;
  const machineIndex = activeNodeIndex !== null ? model.state_machines.findIndex(m => m.node === activeNodeIndex) : -1;
  const machine = machineIndex >= 0 ? model.state_machines[machineIndex] : null;

  return (
    <aside className="bgs-inspector" aria-label="Behavior node properties">
      {activeNodeIndex === null || !model.nodes[activeNodeIndex] ? (
        <div className="nif-geo-info">Select any node on the canvas to inspect and edit its properties.</div>
      ) : (
        <>
          <div className="bgs-inspector-section">
            <div className="bgs-section-title">Properties</div>
            <div className="nif-geo-info">
              #{activeNodeIndex} · {model.nodes[activeNodeIndex].class_name}
            </div>
            <div style={{ fontSize: 12, fontWeight: 600 }}>{model.nodes[activeNodeIndex].name || '(unnamed)'}</div>
            {fieldError && <div className="papyrus-warn">{fieldError}</div>}

            {clip && (
              <ClipFields clip={clip} clipIndex={clipIndex} setFieldDrafts={setFieldDrafts} draftOf={draftOf}
                          commitNumericField={commitNumericField} onQueueEdit={onQueueEdit} onPreviewClip={onPreviewClip} />
            )}

            {blender && (
              <BlenderFields model={model} blender={blender} blenderIndex={blenderIndex} setFieldDrafts={setFieldDrafts}
                             draftOf={draftOf} commitNumericField={commitNumericField} />
            )}

            {machine && (
              <MachineFields machine={machine} machineIndex={machineIndex} setFieldDrafts={setFieldDrafts} draftOf={draftOf}
                             setFieldError={setFieldError} onQueueEdit={onQueueEdit} />
            )}
          </div>

          {bindingOwner && (
            <BindingSection model={model} bindingOwner={bindingOwner} ownerBindings={ownerBindings} newBindPath={newBindPath}
                            setNewBindPath={setNewBindPath} newBindVar={newBindVar} setNewBindVar={setNewBindVar}
                            onQueueEdit={onQueueEdit} />
          )}
        </>
      )}
    </aside>
  );
}
