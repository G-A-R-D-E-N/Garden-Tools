import { useId, useState, type ReactNode } from 'react';
import { Trash2 } from 'lucide-react';
import { useFo4SchemaVersion } from '../../core/fo4Schema';
import HelpTip from '../help/HelpTip';
import {
  hasBit, plural, withBit, type FlagName, diffDraft, type Run, type SceneChanges, ACTION_FLAGS, actionTitle,
  payloadFieldsFor, phaseName, typeLabel, toNumber, unrestorableReason, type SceneAction, type SceneDto, type Spec,
  aliasTitle, repointActorEdits, ACTOR_BEHAVIOR_FLAGS, ACTOR_FLAGS, actionsUsingActor, type SceneActor,
  repointPhaseEdits, PHASE_FLAGS, actionsUsingPhase, type ScenePhase, SCENE_FLAGS, actorAliases, actorOf,
  filterActions, sanitizeFilter, spanLabel, type ActionFilter, enabledCount, actionsCovering,
} from './sceneModel';
import ReadOnlyFieldset from '../ReadOnlyFieldset';

export function Field({ label, topic, children }: { label: string; topic: string; children: (id: string) => ReactNode }) {
  const id = useId();
  return (
    <div className="scene-field">
      <div className="scene-field-head">
        <label htmlFor={id}>{label}</label>
        <HelpTip topicId={topic} />
      </div>
      {children(id)}
    </div>
  );
}

export function FlagBoxes({ label, topic, names, value, onChange }: {
  label: string; topic: string; names: readonly FlagName[]; value: number; onChange: (value: number) => void;
}) {
  useFo4SchemaVersion();
  return (
    <fieldset className="scene-flags">
      <legend>
        <span>{label}</span>
        <HelpTip topicId={topic} />
      </legend>
      {names.map(flag => (
        <label key={flag.bit} className="scene-flag">
          <input type="checkbox" checked={hasBit(value, flag.bit)}
            onChange={e => onChange(withBit(value, flag.bit, e.target.checked))} />
          <span>{flag.label}</span>
        </label>
      ))}
    </fieldset>
  );
}

export function Notice({ tone, children }: { tone: 'warning' | 'info'; children: ReactNode }) {
  return <div className={`scene-notice scene-notice-${tone}`} role={tone === 'warning' ? 'alert' : 'note'}>{children}</div>;
}

export function ConditionsSummary({ label, count, unreadable, onEdit }: {
  label: string; count: number; unreadable: boolean; onEdit: () => void;
}) {
  return (
    <div className="scene-field">
      <div className="scene-field-head">
        <span>{label}</span>
        <HelpTip topicId="scene-conditions" />
      </div>
      {unreadable
        ? <Notice tone="warning">These conditions could not be read; saving here will not change them</Notice>
        : <span className="scene-count">{plural(count, 'condition', 'conditions')}</span>}
      <button type="button" className="sidebar-action-btn" disabled={unreadable} onClick={onEdit}>
        Edit {label.toLowerCase()}
      </button>
    </div>
  );
}

export interface RemoveTarget {
  value: number;
  label: string;
}

export function RemovePanel({ noun, usage, targets, blockedBy, onRepoint, onRemove }: {
  noun: string;
  usage: number;
  targets: RemoveTarget[];
  blockedBy: string | null;
  onRepoint?: (target: number) => void;
  onRemove: () => void;
}) {
  const [target, setTarget] = useState(targets[0]?.value ?? -1);
  return (
    <div className="scene-remove">
      {usage > 0 && (
        <Notice tone="info">
          {plural(usage, 'action uses', 'actions use')} this {noun}. Point {usage === 1 ? 'it' : 'them'} at another {noun} before you remove it.
        </Notice>
      )}
      {usage > 0 && targets.length > 0 && onRepoint && (
        <div className="scene-repoint">
          <Field label="Move them to" topic="scene-usage">
            {id => (
              <select id={id} value={target} onChange={e => setTarget(Number(e.target.value))}>
                {targets.map(entry => <option key={entry.value} value={entry.value}>{entry.label}</option>)}
              </select>
            )}
          </Field>
          <button type="button" className="sidebar-action-btn" onClick={() => onRepoint?.(target)}>
            Re-point {plural(usage, 'action', 'actions')}
          </button>
        </div>
      )}
      {blockedBy && <Notice tone="info">{blockedBy}</Notice>}
      <button type="button" className="sidebar-action-btn sidebar-action-btn--warn"
        disabled={usage > 0 || blockedBy !== null} onClick={onRemove}>
        <Trash2 size={14} /> Remove {noun}
      </button>
    </div>
  );
}

interface ActionFormProps {
  scene: SceneDto;
  action: SceneAction;
  names: ReadonlyMap<number, string>;
  changes: SceneChanges;
  run: Run;
}

export function ActionForm({ scene, action, names, changes, run }: ActionFormProps) {
  const fields = payloadFieldsFor(action.type);
  const linkKeys = new Set(fields.filter(field => field.kind === 'link').map(field => field.key));
  const saved: Spec = {
    name: action.name ?? '',
    actorAlias: action.actorAlias ?? -1,
    startPhase: action.startPhase ?? 0,
    endPhase: action.endPhase ?? 0,
    flags: action.flags ?? 0,
    ...Object.fromEntries(fields.map((field): [string, unknown] => [
      field.key,
      field.kind === 'link' ? String(action.payload[field.key] ?? '') : Number(action.payload[field.key] ?? 0),
    ])),
  };
  const [draft, setDraft] = useState<Spec>(saved);
  const setField = (key: string, value: unknown) => setDraft(current => ({ ...current, [key]: value }));
  const { next, prev, cleared } = diffDraft(draft, saved, linkKeys);
  const aliases = [...new Set([...scene.actors.map(entry => entry.alias), -1])];
  const reason = unrestorableReason(action);
  const clearedLabels = cleared.map(key => fields.find(field => field.key === key)?.label ?? key);

  return (
    <section className="scene-form" aria-label={actionTitle(action)}>
      <h4>{actionTitle(action)}</h4>
      <div className="scene-form-grid">
        <Field label="Action name" topic="scene-action-name">
          {id => <input id={id} type="text" value={String(draft.name)} onChange={e => setField('name', e.target.value)} />}
        </Field>
        <Field label="Action type" topic="scene-action-type">
          {() => <span className="scene-readonly">{typeLabel(action.type)}. The type cannot be changed.</span>}
        </Field>
        <Field label="Actor for this action" topic="scene-action-actor">
          {id => (
            <select id={id} value={Number(draft.actorAlias)} onChange={e => setField('actorAlias', Number(e.target.value))}>
              {aliases.map(alias => <option key={alias} value={alias}>{aliasTitle(alias, names)}</option>)}
            </select>
          )}
        </Field>
        <Field label="Start phase" topic="scene-action-phases">
          {id => (
            <select id={id} value={Number(draft.startPhase)} onChange={e => setField('startPhase', Number(e.target.value))}>
              {scene.phases.map(phase => <option key={phase.index} value={phase.index}>{phaseName(phase)}</option>)}
            </select>
          )}
        </Field>
        <Field label="End phase" topic="scene-action-phases">
          {id => (
            <select id={id} value={Number(draft.endPhase)} onChange={e => setField('endPhase', Number(e.target.value))}>
              {scene.phases.map(phase => <option key={phase.index} value={phase.index}>{phaseName(phase)}</option>)}
            </select>
          )}
        </Field>
        {fields.map(field => (
          <Field key={field.key} label={field.label} topic={field.topic}>
            {id => field.kind === 'link' ? (
              <input id={id} type="text" placeholder="Form ID:Plugin name" value={String(draft[field.key] ?? '')}
                onChange={e => setField(field.key, e.target.value)} />
            ) : (
              <input id={id} type="number" value={String(draft[field.key] ?? 0)}
                onChange={e => setField(field.key, toNumber(e.target.value))} />
            )}
          </Field>
        ))}
      </div>
      <FlagBoxes label="Action options" topic="scene-action-flags" names={ACTION_FLAGS} value={Number(draft.flags)}
        onChange={value => setField('flags', value)} />
      {clearedLabels.length > 0 && (
        <Notice tone="info">
          This tool cannot clear a link yet, so these keep their value: {clearedLabels.join(', ')}.
        </Notice>
      )}
      <div className="scene-form-actions">
        <button type="button" className="sidebar-action-btn" disabled={Object.keys(next).length === 0}
          onClick={() => run(changes.editActions('Change action', [{ index: action.index, next, prev }]))}>
          Apply action changes
        </button>
        <button type="button" className="sidebar-action-btn" disabled={action.index <= 0}
          onClick={() => run(changes.moveAction(action.index, action.index - 1), { kind: 'action', index: action.index - 1 })}>
          Move earlier
        </button>
        <button type="button" className="sidebar-action-btn" disabled={action.index >= scene.actions.length - 1}
          onClick={() => run(changes.moveAction(action.index, action.index + 1), { kind: 'action', index: action.index + 1 })}>
          Move later
        </button>
      </div>
      <RemovePanel noun="action" usage={0} targets={[]}
        blockedBy={reason ? `Removing this action is turned off, because undo could not bring it back. ${reason}` : null}
        onRemove={() => run(changes.removeAction(action), null)} />
    </section>
  );
}

interface ActorFormProps {
  scene: SceneDto;
  actor: SceneActor;
  names: ReadonlyMap<number, string>;
  changes: SceneChanges;
  run: Run;
}

export function ActorForm({ scene, actor, names, changes, run }: ActorFormProps) {
  const saved: Spec = { alias: actor.alias, flags: actor.flags, behaviorFlags: actor.behaviorFlags };
  const [draft, setDraft] = useState<Spec>(saved);
  const setField = (key: string, value: unknown) => setDraft(current => ({ ...current, [key]: value }));
  const { next, prev } = diffDraft(draft, saved);
  const aliases = [...new Set([...scene.actors.map(entry => entry.alias), -1])].filter(alias => alias !== actor.alias);
  const title = aliasTitle(actor.alias, names);

  return (
    <section className="scene-form" aria-label={title}>
      <h4>{title}</h4>
      <div className="scene-form-grid">
        <Field label="Actor alias" topic="scene-actor-alias">
          {id => (
            <input id={id} type="number" value={String(draft.alias)} onChange={e => setField('alias', toNumber(e.target.value))} />
          )}
        </Field>
      </div>
      <FlagBoxes label="Actor options" topic="scene-actor-flags" names={ACTOR_FLAGS} value={Number(draft.flags)}
        onChange={value => setField('flags', value)} />
      <FlagBoxes label="Behaviour pauses" topic="scene-behaviour-flags" names={ACTOR_BEHAVIOR_FLAGS}
        value={Number(draft.behaviorFlags)} onChange={value => setField('behaviorFlags', value)} />
      <div className="scene-form-actions">
        <button type="button" className="sidebar-action-btn" disabled={Object.keys(next).length === 0}
          onClick={() => run(changes.editActor(actor.index, next, prev))}>Apply actor changes</button>
      </div>
      <RemovePanel noun="actor" usage={actionsUsingActor(scene, actor.alias).length}
        targets={aliases.map(alias => ({ value: alias, label: aliasTitle(alias, names) }))}
        blockedBy={null}
        onRepoint={to => run(changes.editActions('Re-point actions', repointActorEdits(scene.actions, actor.alias, to)))}
        onRemove={() => run(changes.removeActor(actor), null)} />
    </section>
  );
}

interface PhaseFormProps {
  scene: SceneDto;
  phase: ScenePhase;
  changes: SceneChanges;
  run: Run;
  onOpenConditions: (path: string, label: string) => void;
}

export function PhaseForm({ scene, phase, changes, run, onOpenConditions }: PhaseFormProps) {
  const saved: Spec = {
    name: phase.name ?? '',
    editorWidth: phase.editorWidth ?? 0,
    flags: phase.flags ?? 0,
    questStageOnStart: phase.questStageOnStart ?? 0,
    questStageOnCompletion: phase.questStageOnCompletion ?? 0,
  };
  const [draft, setDraft] = useState<Spec>(saved);
  const setField = (key: string, value: unknown) => setDraft(current => ({ ...current, [key]: value }));
  const { next, prev } = diffDraft(draft, saved);
  const unreadable = !!phase.startConditionsUnreadable || !!phase.completionConditionsUnreadable;
  const blockedBy = phase.startFragment || phase.completionFragment
    ? 'A script fragment is attached to this phase. Remove the fragment first, then remove the phase.'
    : unreadable ? 'Its conditions could not be read, so removing it would lose them on undo.' : null;

  return (
    <section className="scene-form" aria-label={`Phase ${phase.index + 1}`}>
      <h4>{phaseName(phase)}</h4>
      <div className="scene-form-grid">
        <Field label="Name" topic="scene-phase-name">
          {id => <input id={id} type="text" value={String(draft.name)} onChange={e => setField('name', e.target.value)} />}
        </Field>
        <Field label="Editor width" topic="scene-editor-width">
          {id => (
            <input id={id} type="number" value={String(draft.editorWidth)}
              onChange={e => setField('editorWidth', toNumber(e.target.value))} />
          )}
        </Field>
        <Field label="Quest stage on start" topic="scene-phase-stage">
          {id => (
            <input id={id} type="number" value={String(draft.questStageOnStart)}
              onChange={e => setField('questStageOnStart', toNumber(e.target.value))} />
          )}
        </Field>
        <Field label="Quest stage on completion" topic="scene-phase-stage">
          {id => (
            <input id={id} type="number" value={String(draft.questStageOnCompletion)}
              onChange={e => setField('questStageOnCompletion', toNumber(e.target.value))} />
          )}
        </Field>
      </div>
      <FlagBoxes label="Phase options" topic="scene-phase-flags" names={PHASE_FLAGS} value={Number(draft.flags)}
        onChange={value => setField('flags', value)} />
      <div className="scene-form-actions">
        <button type="button" className="sidebar-action-btn" disabled={Object.keys(next).length === 0}
          onClick={() => run(changes.editPhase(phase.index, next, prev))}>Apply phase changes</button>
        <button type="button" className="sidebar-action-btn" disabled={phase.index <= 0}
          onClick={() => run(changes.movePhase(phase.index, phase.index - 1), { kind: 'phase', index: phase.index - 1 })}>
          Move earlier
        </button>
        <button type="button" className="sidebar-action-btn" disabled={phase.index >= scene.phases.length - 1}
          onClick={() => run(changes.movePhase(phase.index, phase.index + 1), { kind: 'phase', index: phase.index + 1 })}>
          Move later
        </button>
      </div>
      <ConditionsSummary label="Start conditions" count={phase.startConditions?.length ?? 0}
        unreadable={!!phase.startConditionsUnreadable}
        onEdit={() => onOpenConditions(`Phases[${phase.index}].Start Conditions`, 'Start conditions')} />
      <ConditionsSummary label="Completion conditions" count={phase.completionConditions?.length ?? 0}
        unreadable={!!phase.completionConditionsUnreadable}
        onEdit={() => onOpenConditions(`Phases[${phase.index}].Completion Conditions`, 'Completion conditions')} />
      <RemovePanel noun="phase" usage={actionsUsingPhase(scene, phase.index).length}
        targets={scene.phases.filter(other => other.index !== phase.index)
          .map(other => ({ value: other.index, label: phaseName(other) }))}
        blockedBy={blockedBy}
        onRepoint={to => run(changes.editActions('Re-point actions', repointPhaseEdits(scene.actions, phase.index, to)))}
        onRemove={() => run(changes.removePhase(phase), null)} />
    </section>
  );
}

interface SceneSettingsFormProps {
  scene: SceneDto;
  changes: SceneChanges;
  run: Run;
  onOpenConditions: (path: string, label: string) => void;
}

const bits = (...list: number[]) => SCENE_FLAGS.filter(flag => list.includes(flag.bit));

export function SceneSettingsForm({ scene, changes, run, onOpenConditions }: SceneSettingsFormProps) {
  const saved: Spec = { flags: scene.flags ?? 0 };
  const [draft, setDraft] = useState<Spec>(saved);
  const { next, prev } = diffDraft(draft, saved);
  const setFlags = (value: number) => setDraft({ flags: value });

  return (
    <section className="scene-form scene-settings" aria-label="Scene settings">
      <h4>Scene settings</h4>
      <p className="scene-hint">These options apply to the whole scene. Bits this editor does not name are kept when you apply.</p>
      <div className="scene-settings-grid">
        <section className="scene-group" aria-labelledby="scene-settings-quest">
          <h5 id="scene-settings-quest">Quest</h5>
          <Field label="Parent quest" topic="scene-parent-quest">
            {() => <span className="scene-readonly">{scene.parentQuest || 'None'}</span>}
          </Field>
          <FlagBoxes label="Start and stop with the quest" topic="scene-scene-flags" names={bits(0, 1)}
            value={Number(draft.flags)} onChange={setFlags} />
        </section>
        <section className="scene-group" aria-labelledby="scene-settings-timing">
          <h5 id="scene-settings-timing">Timing</h5>
          <FlagBoxes label="Repeat" topic="scene-scene-flags" names={bits(3)}
            value={Number(draft.flags)} onChange={setFlags} />
          <ConditionsSummary label="Scene conditions" count={scene.conditions?.length ?? 0}
            unreadable={!!scene.conditionsUnreadable}
            onEdit={() => onOpenConditions('Conditions', 'Scene conditions')} />
        </section>
        <section className="scene-group" aria-labelledby="scene-settings-behaviour">
          <h5 id="scene-settings-behaviour">Behaviour</h5>
          <FlagBoxes label="Actors and camera" topic="scene-scene-flags" names={bits(4, 6, 9, 11, 12)}
            value={Number(draft.flags)} onChange={setFlags} />
        </section>
        <section className="scene-group" aria-labelledby="scene-settings-flags">
          <h5 id="scene-settings-flags">Flags</h5>
          <FlagBoxes label="Dialogue display" topic="scene-scene-flags" names={bits(2, 5)}
            value={Number(draft.flags)} onChange={setFlags} />
        </section>
      </div>
      <div className="scene-form-actions">
        <button type="button" className="sidebar-action-btn" disabled={Object.keys(next).length === 0}
          onClick={() => run(changes.editScene(next, prev))}>Apply scene changes</button>
      </div>
    </section>
  );
}

interface SceneActionsPanelProps {
  scene: SceneDto;
  selected: number | null;
  revision: number;
  active: boolean;
  filter: ActionFilter;
  names: ReadonlyMap<number, string>;
  changes: SceneChanges;
  run: Run;
  onFilter: (filter: ActionFilter) => void;
  onSelect: (index: number) => void;
}

const optionalNumber = (value: string): number | null => (value === '' ? null : Number(value));

export function SceneActionsPanel({
  scene, selected, revision, active, filter, names, changes, run, onFilter, onSelect,
}: SceneActionsPanelProps) {
  const effective = sanitizeFilter(scene, filter);
  const rows = filterActions(scene, effective);
  const action = scene.actions.find(entry => entry.index === selected);
  const hiddenAction = action !== undefined && !rows.some(entry => entry.index === action.index);
  return (
    <section className="scene-split" aria-label="Actions">
      <div className="scene-list">
        <div className="scene-filters">
          <Field label="Phase" topic="scene-timeline">
            {id => (
              <select id={id} value={effective.phase ?? ''}
                onChange={e => onFilter({ ...effective, phase: optionalNumber(e.target.value) })}>
                <option value="">All phases</option>
                {scene.phases.map(entry => <option key={entry.index} value={entry.index}>{phaseName(entry)}</option>)}
              </select>
            )}
          </Field>
          <Field label="Actor" topic="scene-action-actor">
            {id => (
              <select id={id} value={effective.actor ?? ''}
                onChange={e => onFilter({ ...effective, actor: optionalNumber(e.target.value) })}>
                <option value="">All actors</option>
                {actorAliases(scene).map(alias => <option key={alias} value={alias}>{aliasTitle(alias, names)}</option>)}
              </select>
            )}
          </Field>
        </div>
        {scene.actions.length === 0 && (
          <div className="scene-note">No actions yet. Use Add in the tab bar, then Add action and pick a type.</div>
        )}
        {scene.actions.length > 0 && rows.length === 0 && (
          <div className="scene-note">No actions match these filters.</div>
        )}
        {hiddenAction && <div className="scene-note">{scene.actions.length - rows.length} hidden by the filter</div>}
        {active && rows.length > 0 && (
          <div className="scene-table-wrap">
            <table className="scene-action-table">
              <thead>
                <tr>
                  <th scope="col">#</th>
                  <th scope="col">Type</th>
                  <th scope="col">Name</th>
                  <th scope="col">Actor</th>
                  <th scope="col">Phases</th>
                </tr>
              </thead>
              <tbody>
                {rows.map(entry => (
                  <tr key={entry.index} className={entry.index === selected ? 'is-selected' : undefined}>
                    <td>{entry.index + 1}</td>
                    <td>{typeLabel(entry.type)}</td>
                    <td>
                      <button type="button" className="scene-table-action" onClick={() => onSelect(entry.index)}>
                        {actionTitle(entry)}
                      </button>
                    </td>
                    <td>{aliasTitle(actorOf(entry), names)}</td>
                    <td>{spanLabel(entry, scene.phases.length)}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
      </div>
      <div className="scene-side">
        {action ? (
          <ReadOnlyFieldset>
            <ActionForm key={`action-${action.index}-${revision}`} scene={scene} action={action} names={names}
              changes={changes} run={run} />
          </ReadOnlyFieldset>
        ) : (
          <div className="scene-placeholder">Pick an action in the list to edit its text, phases, actor and options.</div>
        )}
      </div>
    </section>
  );
}

interface SceneActorsPanelProps {
  scene: SceneDto;
  selected: number | null;
  revision: number;
  names: ReadonlyMap<number, string>;
  changes: SceneChanges;
  run: Run;
  onSelect: (index: number) => void;
}

export function SceneActorsPanel({ scene, selected, revision, names, changes, run, onSelect }: SceneActorsPanelProps) {
  const actor = scene.actors.find(entry => entry.index === selected);
  return (
    <section className="scene-split" aria-label="Actors">
      <div className="scene-list">
        {scene.actors.length === 0 && (
          <div className="scene-note">No actors yet. An actor is one quest alias that takes part in the scene. Use Add in the tab bar, then Add actor.</div>
        )}
        <ul className="scene-cards">
          {scene.actors.map(entry => {
            const isSelected = entry.index === selected;
            const title = aliasTitle(entry.alias, names);
            const options = enabledCount(entry.flags, ACTOR_FLAGS) + enabledCount(entry.behaviorFlags, ACTOR_BEHAVIOR_FLAGS);
            return (
              <li key={entry.index}>
                <button type="button" className={`scene-card${isSelected ? ' is-selected' : ''}`}
                  aria-label={title} aria-pressed={isSelected} onClick={() => onSelect(entry.index)}>
                  <span className="scene-card-title">{title}</span>
                  <span className="scene-card-meta">{plural(actionsUsingActor(scene, entry.alias).length, 'action', 'actions')}</span>
                  <span className="scene-card-meta">{plural(options, 'option on', 'options on')}</span>
                </button>
              </li>
            );
          })}
        </ul>
      </div>
      <div className="scene-side">
        {actor ? (
          <ReadOnlyFieldset>
            <ActorForm key={`actor-${actor.index}-${revision}`} scene={scene} actor={actor} names={names} changes={changes} run={run} />
          </ReadOnlyFieldset>
        ) : (
          <div className="scene-placeholder">Pick an actor card to edit its alias, options and behaviour pauses.</div>
        )}
      </div>
    </section>
  );
}

interface ScenePhasesPanelProps {
  scene: SceneDto;
  selected: number | null;
  revision: number;
  changes: SceneChanges;
  run: Run;
  onSelect: (index: number) => void;
  onOpenConditions: (path: string, label: string) => void;
}

export function ScenePhasesPanel({ scene, selected, revision, changes, run, onSelect, onOpenConditions }: ScenePhasesPanelProps) {
  const phase = scene.phases.find(entry => entry.index === selected);
  return (
    <section className="scene-split" aria-label="Phases">
      <div className="scene-list">
        {scene.phases.length === 0 && (
          <div className="scene-note">No phases yet. Use Add in the tab bar, then Add phase.</div>
        )}
        <ul className="scene-cards">
          {scene.phases.map(entry => {
            const unreadable = !!entry.startConditionsUnreadable || !!entry.completionConditionsUnreadable;
            const isSelected = entry.index === selected;
            return (
              <li key={entry.index}>
                <button type="button" className={`scene-card${isSelected ? ' is-selected' : ''}`}
                  aria-label={phaseName(entry)} aria-pressed={isSelected} onClick={() => onSelect(entry.index)}>
                  <span className="scene-card-kicker">Phase {entry.index + 1}</span>
                  <span className="scene-card-title">{phaseName(entry)}</span>
                  <span className="scene-card-meta">{plural(actionsCovering(scene, entry.index), 'action', 'actions')}</span>
                  {(entry.questStageOnStart ?? 0) !== 0 && (
                    <span className="scene-card-meta">Stage {entry.questStageOnStart} on start</span>
                  )}
                  {unreadable && <span className="scene-badge scene-badge-warning">Conditions unreadable</span>}
                </button>
              </li>
            );
          })}
        </ul>
      </div>
      <div className="scene-side">
        {phase ? (
          <ReadOnlyFieldset>
            <PhaseForm key={`phase-${phase.index}-${revision}`} scene={scene} phase={phase} changes={changes} run={run}
              onOpenConditions={onOpenConditions} />
          </ReadOnlyFieldset>
        ) : (
          <div className="scene-placeholder">Pick a phase card to edit its name, quest stages, options and conditions.</div>
        )}
      </div>
    </section>
  );
}
