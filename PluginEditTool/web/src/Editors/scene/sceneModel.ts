import type { ConditionDto, Backend } from '../../core/backend';
import type { FragmentSlot } from '../FragmentCodeForm';
import { parseAliases } from '../quest/questModel';

export interface ScenePhase {
  index: number;
  name?: string;
  editorWidth?: number;
  flags?: number;
  questStageOnStart?: number;
  questStageOnCompletion?: number;
  startConditions?: ConditionDto[];
  startConditionsUnreadable?: boolean;
  completionConditions?: ConditionDto[];
  completionConditionsUnreadable?: boolean;
  startFragment?: { script: string; function: string };
  completionFragment?: { script: string; function: string };
}

export interface SceneActor {
  index: number;
  alias: number;
  flags: number;
  behaviorFlags: number;
}

export interface SceneAction {
  index: number;
  type: number;
  typeName?: string;
  name?: string;
  actorAlias?: number;
  flags?: number;
  startPhase?: number;
  endPhase?: number;
  payload: Record<string, unknown>;
}

export interface SceneDto {
  formKey: string;
  editorId?: string;
  structureError?: string;
  flags?: number;
  parentQuest?: string | null;
  phases: ScenePhase[];
  actors: SceneActor[];
  actions: SceneAction[];
  conditions?: ConditionDto[];
  conditionsUnreadable?: boolean;
  fragmentScript?: string;
  beginFragment?: { script: string; function: string };
  endFragment?: { script: string; function: string };
}

export interface ConditionsTarget {
  path: string;
  label: string;
  rows: ConditionDto[];
}

export type Selection = { kind: 'phase' | 'actor' | 'action'; index: number } | null;

export type Spec = Record<string, unknown>;

export function parseScene(raw: string | object): SceneDto {
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as Partial<SceneDto>;
  return { formKey: '', phases: [], actors: [], actions: [], ...parsed } as SceneDto;
}

export const ACTION_TYPES = [
  { type: 0, label: 'Dialogue' },
  { type: 1, label: 'Package' },
  { type: 2, label: 'Timer' },
  { type: 3, label: 'Player Dialogue' },
  { type: 4, label: 'Start Scene' },
  { type: 5, label: 'NPC Response Dialogue' },
  { type: 6, label: 'Radio' },
] as const;

export const typeLabel = (type: number): string =>
  ACTION_TYPES.find(entry => entry.type === type)?.label ?? `Type ${type}`;

export interface PayloadField {
  key: string;
  label: string;
  kind: 'link' | 'number';
  topic: string;
}

const link = (key: string, label: string, topic: string): PayloadField => ({ key, label, kind: 'link', topic });
const numeric = (key: string, label: string, topic: string): PayloadField => ({ key, label, kind: 'number', topic });

const SIDES = ['Positive', 'Negative', 'Neutral', 'Question'] as const;
const replyFields = (who: 'player' | 'npc', owner: string): PayloadField[] =>
  SIDES.flatMap(side => [
    link(`${who}${side}Response`, `${owner} ${side.toLowerCase()} reply`, 'scene-reply'),
    link(`${who}${side}DialogueSubtype`, `${owner} ${side.toLowerCase()} subtype`, 'scene-subtype'),
  ]);

const TOPIC = link('topic', 'Topic', 'scene-topic');
const SUBTYPE = link('dialogueSubtype', 'Dialogue subtype', 'scene-subtype');
const AUDIO = link('audioOutputOverride', 'Audio output override', 'scene-audio');
const LOOPING_MIN = numeric('loopingMin', 'Looping minimum (seconds)', 'scene-looping');
const LOOPING_MAX = numeric('loopingMax', 'Looping maximum (seconds)', 'scene-looping');
const TARGET = numeric('dialogueTargetActor', 'Target actor alias', 'scene-target');

const PAYLOAD_BY_TYPE: Record<number, PayloadField[]> = {
  0: [
    TOPIC, SUBTYPE, link('animArchType', 'Animation archetype', 'scene-anim'), AUDIO, LOOPING_MIN, LOOPING_MAX,
    numeric('emotionType', 'Emotion type', 'scene-emotion'), numeric('emotionValue', 'Emotion value', 'scene-emotion'),
    numeric('cameraFovOnPlayerCamera', 'Camera field of view', 'scene-camera'),
    numeric('cameraRateOfChange', 'Camera rate of change', 'scene-camera'),
  ],
  1: [],
  2: [numeric('timerMin', 'Timer minimum (seconds)', 'scene-timer'), numeric('timerMax', 'Timer maximum (seconds)', 'scene-timer')],
  3: [AUDIO, ...replyFields('player', 'Player'), ...replyFields('npc', 'NPC'), TARGET],
  4: [link('startSceneTopic', 'Start topic', 'scene-start-topic')],
  5: [AUDIO, ...replyFields('player', 'Player')],
  6: [TOPIC, link('playSound', 'Sound', 'scene-sound'), LOOPING_MAX, SUBTYPE],
};

export const payloadFieldsFor = (type: number): PayloadField[] => PAYLOAD_BY_TYPE[type] ?? [];

export const PAYLOAD_KEYS: ReadonlySet<string> = new Set(Object.values(PAYLOAD_BY_TYPE).flat().map(field => field.key));

export function unrestorableReason(action: SceneAction): string | null {
  if (action.type === 1) return 'A Package action holds a package list that this editor cannot put back on undo.';
  const keys = Object.keys(action.payload).filter(key => action.payload[key] !== null && !PAYLOAD_KEYS.has(key));
  return keys.length > 0
    ? `This action has settings that this editor cannot put back on undo (${keys.join(', ')}).`
    : null;
}

export interface FlagName {
  bit: number;
  label: string;
}

export const ACTION_FLAGS: readonly FlagName[] = [
  { bit: 7, label: 'Player Positive Use Dialogue Subtype / Hold Into Next Scene' },
  { bit: 8, label: 'Player Negative Use Dialogue Subtype' },
  { bit: 9, label: 'Player Neutral Use Dialogue Subtype' },
  { bit: 10, label: 'Use Dialogue Subtype' },
  { bit: 11, label: 'Player Question Use Dialogue Subtype' },
  { bit: 12, label: 'Keep/Clear Target on Action End' },
  { bit: 14, label: 'Run on End of Phase' },
  { bit: 15, label: 'Face Target' },
  { bit: 16, label: 'Looping' },
  { bit: 17, label: 'Headtrack Player' },
  { bit: 19, label: 'Ignore For Completion' },
  { bit: 21, label: 'Camera Speaker Target' },
  { bit: 22, label: 'Complete Face Target' },
  { bit: 27, label: 'NPC Positive Use Dialogue Subtype' },
  { bit: 28, label: 'NPC Negative Use Dialogue Subtype' },
  { bit: 29, label: 'NPC Neutral Use Dialogue Subtype' },
  { bit: 30, label: 'NPC Question Use Dialogue Subtype' },
];

export const PHASE_FLAGS: readonly FlagName[] = [
  { bit: 0, label: 'Start - WalkAway Phase' },
  { bit: 1, label: "Don't Run End Scripts on Scene Jump" },
  { bit: 2, label: 'Start - Inherit In Templated Scenes' },
];

export const ACTOR_FLAGS: readonly FlagName[] = [
  { bit: 0, label: 'No Player Activation' },
  { bit: 1, label: 'Optional' },
  { bit: 2, label: 'Run Only Scene Packages' },
  { bit: 3, label: 'No Command State' },
];

export const ACTOR_BEHAVIOR_FLAGS: readonly FlagName[] = [
  { bit: 0, label: 'Death Pause' },
  { bit: 1, label: 'Death End' },
  { bit: 2, label: 'Combat Pause' },
  { bit: 3, label: 'Combat End' },
  { bit: 4, label: 'Dialogue Pause' },
  { bit: 5, label: 'Dialogue End' },
  { bit: 6, label: 'OBS_COM Pause' },
  { bit: 7, label: 'OBS_COM End' },
];

export const SCENE_FLAGS: readonly FlagName[] = [
  { bit: 0, label: 'Begin on Quest Start' },
  { bit: 1, label: 'Stop on Quest End' },
  { bit: 2, label: 'Show All Text' },
  { bit: 3, label: 'Repeat Conditions While True' },
  { bit: 4, label: 'Interruptible' },
  { bit: 5, label: 'Has Player Dialogue' },
  { bit: 6, label: 'Prevent Player Exit Dialogue' },
  { bit: 9, label: 'Pause Actors Current Scenes' },
  { bit: 11, label: 'Disable Dialogue Camera' },
  { bit: 12, label: 'No Follower Idle Chatter' },
];

export const hasBit = (value: number | undefined, bit: number): boolean => ((value ?? 0) & (1 << bit)) !== 0;

export const withBit = (value: number, bit: number, on: boolean): number =>
  (on ? value | (1 << bit) : value & ~(1 << bit)) >>> 0;

export const actionsUsingActor = (scene: SceneDto, alias: number): SceneAction[] =>
  scene.actions.filter(action => action.actorAlias === alias);

export const actionsUsingPhase = (scene: SceneDto, index: number): SceneAction[] =>
  scene.actions.filter(action => action.startPhase === index || action.endPhase === index);

export const phaseName = (phase: ScenePhase): string => phase.name || `Phase ${phase.index + 1}`;

export const aliasLabel = (alias: number): string => (alias >= 0 ? `Alias ${alias}` : 'No alias set');

export const actorName = (actor: SceneActor): string => aliasLabel(actor.alias);

export const actionTitle = (action: SceneAction): string => action.name || typeLabel(action.type);

export const plural = (count: number, one: string, many: string): string => `${count} ${count === 1 ? one : many}`;

export function actionColumns(action: SceneAction, phaseCount: number): { first: number; last: number } | null {
  if (phaseCount === 0) return null;
  const start = action.startPhase ?? 0;
  const end = action.endPhase ?? start;
  const clamp = (value: number) => Math.min(Math.max(value, 0), phaseCount - 1);
  return { first: clamp(Math.min(start, end)), last: clamp(Math.max(start, end)) };
}

export const toNumber = (text: string): number => {
  const value = Number(text);
  return Number.isFinite(value) ? value : 0;
};

export interface Change {
  label: string;
  apply: () => Promise<void>;
  revert: () => Promise<void>;
}

export type Run = (change: Change, after?: Selection) => void;

type Step = () => unknown;

const steps = (...list: Step[]) => async (): Promise<void> => {
  for (const step of list) await step();
};

const LINK_REVERT_MESSAGE =
  'This change cannot be undone: the link was empty before, and this tool cannot clear a link yet.';

const revertable = (spec: Spec, step: Step): Step => () => {
  if (Object.values(spec).includes(null)) throw new Error(LINK_REVERT_MESSAGE);
  return step();
};

const withoutUndefined = (spec: Spec): Spec =>
  Object.fromEntries(Object.entries(spec).filter(([, value]) => value !== undefined));

export const phaseSpec = (phase: ScenePhase): Spec => withoutUndefined({
  name: phase.name ?? '',
  editorWidth: phase.editorWidth,
  flags: phase.flags,
  questStageOnStart: phase.questStageOnStart,
  questStageOnCompletion: phase.questStageOnCompletion,
});

function phaseRestoreSpec(phase: ScenePhase): Spec {
  const spec = phaseSpec(phase);
  if (!phase.startConditionsUnreadable) spec.startConditions = phase.startConditions ?? [];
  if (!phase.completionConditionsUnreadable) spec.completionConditions = phase.completionConditions ?? [];
  return spec;
}

export function actionRestoreSpec(action: SceneAction): Spec {
  const payload = Object.fromEntries(
    Object.entries(action.payload).filter(([key, value]) => value !== null && value !== undefined && PAYLOAD_KEYS.has(key)));
  return {
    ...payload,
    name: action.name ?? '',
    actorAlias: action.actorAlias ?? -1,
    flags: action.flags ?? 0,
    startPhase: action.startPhase ?? 0,
    endPhase: action.endPhase ?? 0,
  };
}

export interface ActionEdit {
  index: number;
  next: Spec;
  prev: Spec;
}

export function repointActorEdits(actions: SceneAction[], fromAlias: number, toAlias: number): ActionEdit[] {
  return actions
    .filter(action => action.actorAlias === fromAlias)
    .map(action => ({ index: action.index, next: { actorAlias: toAlias }, prev: { actorAlias: fromAlias } }));
}

export function repointPhaseEdits(actions: SceneAction[], fromPhase: number, toPhase: number): ActionEdit[] {
  return actions.flatMap(action => {
    const next: Spec = {};
    const prev: Spec = {};
    if (action.startPhase === fromPhase) {
      next.startPhase = toPhase;
      prev.startPhase = fromPhase;
    }
    if (action.endPhase === fromPhase) {
      next.endPhase = toPhase;
      prev.endPhase = fromPhase;
    }
    return Object.keys(next).length > 0 ? [{ index: action.index, next, prev }] : [];
  });
}

export function diffDraft(draft: Spec, saved: Spec, linkKeys: ReadonlySet<string> = new Set<string>()) {
  const next: Spec = {};
  const prev: Spec = {};
  const cleared: string[] = [];
  for (const key of Object.keys(draft)) {
    if (draft[key] === saved[key]) continue;
    if (linkKeys.has(key) && draft[key] === '') {
      cleared.push(key);
      continue;
    }
    next[key] = draft[key];
    prev[key] = linkKeys.has(key) && saved[key] === '' ? null : saved[key];
  }
  return { next, prev, cleared };
}

export function sceneChanges(b: Backend, plugin: string, scene: string) {
  const addPhase = (index: number): Change => ({
    label: 'Add phase',
    apply: steps(() => b.AddScenePhase(plugin, scene, index)),
    revert: steps(() => b.RemoveScenePhase(plugin, scene, index)),
  });

  const movePhase = (from: number, to: number): Change => ({
    label: 'Move phase',
    apply: steps(() => b.MoveScenePhase(plugin, scene, from, to)),
    revert: steps(() => b.MoveScenePhase(plugin, scene, to, from)),
  });

  const removePhase = (phase: ScenePhase): Change => ({
    label: 'Remove phase',
    apply: steps(() => b.RemoveScenePhase(plugin, scene, phase.index)),
    revert: steps(
      () => b.AddScenePhase(plugin, scene, phase.index),
      () => b.SetScenePhase(plugin, scene, phase.index, phaseRestoreSpec(phase)),
    ),
  });

  const editPhase = (index: number, next: Spec, prev: Spec): Change => ({
    label: 'Change phase',
    apply: steps(() => b.SetScenePhase(plugin, scene, index, next)),
    revert: steps(() => b.SetScenePhase(plugin, scene, index, prev)),
  });

  const addActor = (index: number): Change => ({
    label: 'Add actor',
    apply: steps(() => b.AddSceneActor(plugin, scene, index)),
    revert: steps(() => b.RemoveSceneActor(plugin, scene, index)),
  });

  const removeActor = (actor: SceneActor): Change => ({
    label: 'Remove actor',
    apply: steps(() => b.RemoveSceneActor(plugin, scene, actor.index)),
    revert: steps(
      () => b.AddSceneActor(plugin, scene, actor.index),
      () => b.SetSceneActor(plugin, scene, actor.index, {
        alias: actor.alias,
        flags: actor.flags,
        behaviorFlags: actor.behaviorFlags,
      }),
    ),
  });

  const editActor = (index: number, next: Spec, prev: Spec): Change => ({
    label: 'Change actor',
    apply: steps(() => b.SetSceneActor(plugin, scene, index, next)),
    revert: steps(() => b.SetSceneActor(plugin, scene, index, prev)),
  });

  const editActions = (label: string, edits: ActionEdit[]): Change => ({
    label,
    apply: steps(...edits.map(edit => () => b.SetSceneAction(plugin, scene, edit.index, edit.next))),
    revert: steps(...edits.map(edit => revertable(edit.prev, () => b.SetSceneAction(plugin, scene, edit.index, edit.prev)))),
  });

  const addAction = (index: number, type: number, spec: Spec): Change => ({
    label: 'Add action',
    apply: steps(
      () => b.AddSceneAction(plugin, scene, index, type),
      () => b.SetSceneAction(plugin, scene, index, spec),
    ),
    revert: steps(() => b.RemoveSceneAction(plugin, scene, index)),
  });

  const removeAction = (action: SceneAction): Change => ({
    label: 'Remove action',
    apply: steps(() => b.RemoveSceneAction(plugin, scene, action.index)),
    revert: steps(
      () => b.AddSceneAction(plugin, scene, action.index, action.type),
      () => b.SetSceneAction(plugin, scene, action.index, actionRestoreSpec(action)),
    ),
  });

  const moveAction = (from: number, to: number): Change => ({
    label: 'Move action',
    apply: steps(() => b.MoveSceneAction(plugin, scene, from, to)),
    revert: steps(() => b.MoveSceneAction(plugin, scene, to, from)),
  });

  const editScene = (next: Spec, prev: Spec): Change => ({
    label: 'Change scene',
    apply: steps(() => b.SetScene(plugin, scene, next)),
    revert: steps(() => b.SetScene(plugin, scene, prev)),
  });

  return {
    addPhase, movePhase, removePhase, editPhase, addActor, removeActor, editActor,
    editActions, addAction, removeAction, moveAction, editScene,
  };
}

export type SceneChanges = ReturnType<typeof sceneChanges>;

export const readConditions = async (b: Backend, plugin: string, scene: string, path: string): Promise<ConditionDto[]> =>
  JSON.parse(await b.GetConditionsAt(plugin, scene, path));

export const writeConditions = async (
  b: Backend, plugin: string, scene: string, path: string, rows: ConditionDto[],
): Promise<void> => {
  await b.SetConditionsAt(plugin, scene, path, JSON.stringify(rows));
};

export type SceneTab = 'overview' | 'timeline' | 'phases' | 'actors' | 'actions' | 'fragments' | 'settings';

export const SCENE_TABS: readonly { id: SceneTab; label: string }[] = [
  { id: 'overview', label: 'Overview' },
  { id: 'timeline', label: 'Timeline' },
  { id: 'phases', label: 'Phases' },
  { id: 'actors', label: 'Actors' },
  { id: 'actions', label: 'Actions' },
  { id: 'fragments', label: 'Fragments' },
  { id: 'settings', label: 'Settings' },
];

export const NO_NAMES: ReadonlyMap<number, string> = new Map();

export const tabLabel = (tab: SceneTab): string => SCENE_TABS.find(entry => entry.id === tab)?.label ?? '';

export const tabForSelection = (selection: NonNullable<Selection>): SceneTab =>
  selection.kind === 'phase' ? 'phases' : selection.kind === 'actor' ? 'actors' : 'actions';

export interface TabItem {
  id: SceneTab;
  label: string;
  count?: number;
  badge?: 'problem';
}

const hasProblem = (scene: SceneDto, tab: SceneTab): boolean => {
  switch (tab) {
    case 'overview': return !!scene.structureError;
    case 'phases': return scene.phases.some(phase => !!phase.startConditionsUnreadable || !!phase.completionConditionsUnreadable);
    case 'settings': return !!scene.conditionsUnreadable;
    default: return false;
  }
};

export function sceneTabItems(scene: SceneDto): TabItem[] {
  return SCENE_TABS.map(({ id, label }) => {
    const badge = hasProblem(scene, id) ? 'problem' as const : undefined;
    if (id === 'phases') return { id, label, count: scene.phases.length, badge };
    if (id === 'actors') return { id, label, count: scene.actors.length, badge };
    if (id === 'actions') return { id, label, count: scene.actions.length, badge };
    return { id, label, badge };
  });
}

export interface ActionFilter {
  phase: number | null;
  actor: number | null;
}

export const NO_FILTER: ActionFilter = { phase: null, actor: null };

export const actorOf = (action: SceneAction): number => action.actorAlias ?? -1;

export function filterActions(scene: SceneDto, filter: ActionFilter): SceneAction[] {
  return scene.actions.filter(action => {
    if (filter.actor !== null && actorOf(action) !== filter.actor) return false;
    if (filter.phase === null) return true;
    const span = actionColumns(action, scene.phases.length);
    return span !== null && span.first <= filter.phase && filter.phase <= span.last;
  });
}

export const actorAliases = (scene: SceneDto): number[] =>
  [...new Set([...scene.actors.map(actor => actor.alias), ...scene.actions.map(actorOf)])].sort((a, b) => a - b);

export const actionsCovering = (scene: SceneDto, phaseIndex: number): number =>
  filterActions(scene, { phase: phaseIndex, actor: null }).length;

export const enabledCount = (value: number | undefined, names: readonly FlagName[]): number =>
  names.filter(flag => ((value ?? 0) & (1 << flag.bit)) !== 0).length;

export const phaseLabel = (phase: ScenePhase): string =>
  phase.name ? `Phase ${phase.index + 1}: ${phase.name}` : `Phase ${phase.index + 1}`;

export const aliasTitle = (alias: number, names: ReadonlyMap<number, string>): string => {
  const name = names.get(alias);
  return name ? `${aliasLabel(alias)} · ${name}` : aliasLabel(alias);
};

export const spanLabel = (action: SceneAction, phaseCount: number): string => {
  const span = actionColumns(action, phaseCount);
  if (!span) return 'No phase';
  return span.first === span.last ? `Phase ${span.first + 1}` : `Phases ${span.first + 1} to ${span.last + 1}`;
};

const DETAIL_KEYS = ['topic', 'startSceneTopic', 'playSound'] as const;

export function actionDetail(action: SceneAction): string {
  for (const key of DETAIL_KEYS) {
    const value = action.payload[key];
    if (typeof value === 'string' && value !== '') return value;
  }
  return '';
}

export function sceneCrumbs(scene: SceneDto, selection: Selection, tab: SceneTab, names: ReadonlyMap<number, string>): string[] {
  if (!selection || tabForSelection(selection) !== tab) return ['Scene', tabLabel(tab)];
  if (selection.kind === 'phase') {
    const phase = scene.phases.find(entry => entry.index === selection.index);
    if (phase) return ['Scene', phaseLabel(phase)];
  }
  if (selection.kind === 'actor') {
    const actor = scene.actors.find(entry => entry.index === selection.index);
    if (actor) return ['Scene', 'Actors', aliasTitle(actor.alias, names)];
  }
  if (selection.kind === 'action') {
    const action = scene.actions.find(entry => entry.index === selection.index);
    if (action) {
      const span = actionColumns(action, scene.phases.length);
      const phase = span ? scene.phases[span.first] : undefined;
      return ['Scene', ...(phase ? [phaseLabel(phase)] : []), `Action ${action.index + 1} (${actionTitle(action)})`];
    }
  }
  return ['Scene', tabLabel(tab)];
}

export const sanitizeFilter = (scene: SceneDto, filter: ActionFilter): ActionFilter => ({
  phase: filter.phase !== null && filter.phase < scene.phases.length ? filter.phase : null,
  actor: filter.actor !== null && actorAliases(scene).includes(filter.actor) ? filter.actor : null,
});

export interface OutlineGroup {
  phase: ScenePhase | null;
  actions: SceneAction[];
}

export function outline(scene: SceneDto): OutlineGroup[] {
  const groups: OutlineGroup[] = scene.phases.map(phase => ({ phase, actions: [] }));
  const loose: SceneAction[] = [];
  for (const action of scene.actions) {
    const span = actionColumns(action, scene.phases.length);
    const group = span ? groups[span.first] : undefined;
    if (group) group.actions.push(action);
    else loose.push(action);
  }
  return loose.length > 0 ? [...groups, { phase: null, actions: loose }] : groups;
}

export function questAliasNames(raw: string | object): ReadonlyMap<number, string> {
  const parsed: unknown = typeof raw === 'string' ? JSON.parse(raw) : raw;
  return new Map(parseAliases(parsed)
    .filter(alias => alias.name !== '')
    .map((alias): [number, string] => [alias.id, alias.name]));
}

const pad = (value: number): string => String(value).padStart(2, '0');

export function sceneFragmentSlots(scene: SceneDto): FragmentSlot[] {
  const whole: FragmentSlot[] = [
    { id: '-1:0', label: 'Scene begin (when the scene starts)', functionName: 'Fragment_Begin', bound: scene.beginFragment },
    { id: '-1:1', label: 'Scene end (when the scene ends)', functionName: 'Fragment_End', bound: scene.endFragment },
  ];
  const phases = scene.phases.flatMap(phase => [
    { id: `${phase.index}:0`, label: `${phaseLabel(phase)}, start`, functionName: `Fragment_Phase_${pad(phase.index + 1)}_Begin`,
      bound: phase.startFragment },
    { id: `${phase.index}:1`, label: `${phaseLabel(phase)}, completion`, functionName: `Fragment_Phase_${pad(phase.index + 1)}_End`,
      bound: phase.completionFragment },
  ]);
  return [...whole, ...phases];
}

export function fragmentSlotTarget(id: string): { phase: number; end: number } {
  const [phase, end] = id.split(':').map(Number);
  return { phase, end };
}
