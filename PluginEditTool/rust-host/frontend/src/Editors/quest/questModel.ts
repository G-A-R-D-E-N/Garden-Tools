import { type Backend } from '../../core/backend';
import { fo4SchemaTables } from '../../core/fo4Schema';
import { stringsLanguage } from '../../i18n/languages';

export type AliasKind = 'reference' | 'location' | 'collection';

export interface StageLogEntry {
  logText: string;
  note: string;
  flags: number;
  conditions?: unknown[];
  conditionsUnreadable?: boolean;
  textMissing?: boolean;
  logTextId?: number;
  native?: string;
}
export interface QuestStage { index: number; flags: number; logEntries: StageLogEntry[]; }
export interface StageSelection { index: number; }
export interface StageJump { from: number; to: number; function: string; }
export type StageEdit = (current: QuestStage[]) => QuestStage[];
export interface ObjectiveTarget { alias: number; aliasName: string; flags: number; }
export interface QuestObjective { index: number; flags: number; displayText: string; targets: ObjectiveTarget[]; textMissing?: boolean; }
export interface CollectionEntry { id: number; maxInitialFillCount: number | null; }
export interface QuestAlias {
  id: number;
  kind: AliasKind;
  name: string;
  flags: number | null;
  collectionEntries: CollectionEntry[];
  fill?: Record<string, unknown>;
  conditions?: unknown[];
  conditionsUnreadable?: boolean;
}

export interface FlagOption { bit: number; label: string; }

export const STAGE_FLAG_OPTIONS: readonly FlagOption[] = fo4SchemaTables.questStageFlags;

export const LOG_ENTRY_FLAG_OPTIONS: readonly FlagOption[] = fo4SchemaTables.questLogEntryFlags;

export const OBJECTIVE_FLAG_OPTIONS: readonly FlagOption[] = fo4SchemaTables.questObjectiveFlags;

export const ALIAS_KINDS: readonly AliasKind[] = fo4SchemaTables.questAliasKinds as unknown as AliasKind[];

interface RawLogEntry { logText?: string | null; logTextId?: number | null; note?: string | null; flags: number; conditions?: unknown; conditionsUnreadable?: boolean; textMissing?: boolean; native?: string; }
interface RawStage { index: number; flags: number; logEntries?: RawLogEntry[]; }
interface RawTarget { alias: number; aliasName?: string; flags: number; }
interface RawObjective { index: number; flags: number; displayText?: string | null; targets?: RawTarget[]; textMissing?: boolean; }
interface RawCollectionEntry { id: number; maxInitialFillCount?: number; }
interface RawAlias {
  id?: number;
  kind: AliasKind;
  name?: string;
  flags?: number;
  entries?: RawCollectionEntry[];
  collectionEntries?: RawCollectionEntry[];
  conditions?: unknown;
}

function parseLogEntry(entry: RawLogEntry): StageLogEntry {
  const base = {
    logText: entry.logText ?? '',
    note: entry.note ?? '',
    flags: entry.flags,
    ...(typeof entry.logTextId === 'number' ? { logTextId: entry.logTextId } : {}),
    ...(entry.textMissing === true ? { textMissing: true } : {}),
    ...(typeof entry.native === 'string' ? { native: entry.native } : {}),
  };
  return Array.isArray(entry.conditions) && entry.conditionsUnreadable !== true
    ? { ...base, conditions: entry.conditions }
    : { ...base, conditionsUnreadable: true };
}

export function parseStages(raw: unknown): QuestStage[] {
  const rows = (raw as { stages?: RawStage[] } | null)?.stages ?? [];
  return rows.map(row => ({
    index: row.index,
    flags: row.flags,
    logEntries: (row.logEntries ?? []).map(parseLogEntry),
  }));
}

export function parseObjectives(raw: unknown): QuestObjective[] {
  const rows = (raw as { objectives?: RawObjective[] } | null)?.objectives ?? [];
  return rows.map(row => ({
    index: row.index,
    flags: row.flags,
    displayText: row.displayText ?? '',
    targets: (row.targets ?? []).map(target => ({
      alias: target.alias,
      aliasName: target.aliasName ?? '',
      flags: target.flags,
    })),
    ...(row.textMissing === true ? { textMissing: true } : {}),
  }));
}

export function parseAliases(raw: unknown): QuestAlias[] {
  const rows = (raw as { aliases?: RawAlias[] } | null)?.aliases ?? [];
  return rows.map(row => {
    const entries = row.entries ?? row.collectionEntries ?? [];
    return {
      id: row.id ?? entries[0]?.id ?? 0,
      kind: row.kind,
      name: row.name ?? '',
      flags: row.flags ?? null,
      collectionEntries: entries.map(entry => ({
        id: entry.id,
        maxInitialFillCount: entry.maxInitialFillCount ?? null,
      })),
      ...(row.kind === 'collection' ? {} : Array.isArray(row.conditions)
        ? { conditions: row.conditions }
        : { conditionsUnreadable: true }),
    };
  });
}

export function stagesJson(stages: QuestStage[]): string {
  return JSON.stringify(stages.map(stage => ({
    index: stage.index,
    flags: stage.flags,
    logEntries: stage.logEntries.map(entry => ({
      flags: entry.flags,
      ...(entry.logText || entry.textMissing || entry.logTextId !== undefined ? { logText: entry.logText } : {}),
      ...(entry.logTextId !== undefined ? { logTextId: entry.logTextId } : {}),
      ...(entry.textMissing ? { textMissing: true } : {}),
      ...(entry.note ? { note: entry.note } : {}),
      ...(entry.conditionsUnreadable ? {} : { conditions: entry.conditions ?? [] }),
      ...(entry.native === undefined ? {} : { native: entry.native }),
    })),
  })));
}

export function objectivesJson(objectives: QuestObjective[]): string {
  return JSON.stringify(objectives.map(objective => ({
    index: objective.index,
    flags: objective.flags,
    displayText: objective.displayText,
    targets: objective.targets.map(target => ({ alias: target.alias, flags: target.flags })),
    ...(objective.textMissing ? { textMissing: true } : {}),
  })));
}

export function aliasesJson(aliases: QuestAlias[]): string {
  return JSON.stringify(aliases.map(alias => {
    const row: Record<string, unknown> = { kind: alias.kind };
    if (alias.kind === 'collection') {
      row.entries = alias.collectionEntries.map(entry => (
        entry.maxInitialFillCount === null
          ? { id: entry.id }
          : { id: entry.id, maxInitialFillCount: entry.maxInitialFillCount }
      ));
      if (alias.flags !== null) row.flags = alias.flags;
    } else {
      row.id = alias.id;
      row.flags = alias.flags;
    }
    row.name = alias.name === '' ? null : alias.name;
    if (alias.conditions && !alias.conditionsUnreadable) row.conditions = alias.conditions;
    if (alias.fill) Object.assign(row, alias.fill);
    return row;
  }));
}

export function afterTextEdit<T extends { textMissing?: boolean }>(row: T, text: string): T {
  return text === '' ? row : { ...row, textMissing: undefined };
}

export function renumberObjective(objective: QuestObjective, index: number): QuestObjective {
  return index === objective.index ? objective : { ...objective, index, textMissing: undefined };
}

export function toggleBit(flags: number, bit: number, on: boolean): number {
  return on ? flags | bit : flags & ~bit;
}

export const normalizeFormKey = (formKey: string) => formKey.trim().toLowerCase();

export function duplicateNumbers(values: number[]): number[] {
  const counts = new Map<number, number>();
  for (const value of values) counts.set(value, (counts.get(value) ?? 0) + 1);
  return [...counts].filter(([, count]) => count > 1).map(([value]) => value).sort((a, b) => a - b);
}

export function duplicateObjectiveNumbers(objectives: QuestObjective[]): number[] {
  return duplicateNumbers(objectives.map(objective => objective.index));
}

export function duplicateObjectiveWarning(objectives: QuestObjective[]): string {
  const numbers = duplicateObjectiveNumbers(objectives);
  if (numbers.length === 0) return '';
  return `Two or more objectives use the same number (${numbers.join(', ')}). Each objective needs its own number, `
    + 'so change one of them.';
}

const PAD = 12;
const BOX_WIDTH = 220;
const STAGE_HEIGHT = 124;
const COLUMN_GAP = 48;
const END_GAP_Y = 20;
const END_HEIGHT = 42;
const END_GAP_X = 8;
const JUMP_LANE = 40;
const ARC_BOW = 12;

function questEndings(): { flag: FlagOption; badge: string }[] {
  const badges = ['Completes quest', 'Fails quest'];
  return LOG_ENTRY_FLAG_OPTIONS.slice(0, badges.length).map((flag, index) => ({
    flag,
    badge: badges[index],
  }));
}

export type FlowState = 'ok' | 'problem' | 'ending';

export interface FlowBox {
  id: string;
  kind: 'stage' | 'end';
  stageIndex: number;
  x: number;
  y: number;
  width: number;
  height: number;
  text: string;
  badges: string[];
  state: FlowState;
}

export interface FlowArrow {
  id: string;
  kind: 'next' | 'ends' | 'jump';
  from: string;
  to: string;
  title: string;
  x1: number;
  y1: number;
  x2: number;
  y2: number;
  d?: string;
}

export interface FlowChart {
  boxes: FlowBox[];
  arrows: FlowArrow[];
  width: number;
  height: number;
}

const stageId = (index: number) => `stage:${index}`;

const columnX = (column: number) => PAD + column * (BOX_WIDTH + COLUMN_GAP);

export const hasFlag = (stage: QuestStage, bit: number) => stage.logEntries.some(entry => (entry.flags & bit) !== 0);

const journalLine = (text: string): string => text.split(/\r?\n/).map(part => part.trim()).find(part => part !== '') ?? '';

export function journalEntryIndex(stage: QuestStage): number {
  const at = stage.logEntries.findIndex(entry => journalLine(entry.logText) !== '');
  return at === -1 ? 0 : at;
}

function firstJournalLine(stage: QuestStage): string {
  const entry = stage.logEntries[journalEntryIndex(stage)];
  return entry ? journalLine(entry.logText) : '';
}

export const isProblemStage = (stage: QuestStage, objectiveNumbers: ReadonlySet<number>) =>
  firstJournalLine(stage) === '' && !objectiveNumbers.has(stage.index);

export function buildFlowChart(stages: QuestStage[], objectives: QuestObjective[], jumps: StageJump[] = []): FlowChart {
  const ordered = [...stages].sort((a, b) => a.index - b.index);
  const objectiveNumbers = new Set(objectives.map(objective => objective.index));
  const centres = new Map<number, number>(ordered.map((stage, column): [number, number] => [stage.index, columnX(column) + BOX_WIDTH / 2]));
  const links = jumps.flatMap(jump => {
    const from = centres.get(jump.from);
    const to = centres.get(jump.to);
    return from === undefined || to === undefined || jump.from === jump.to ? [] : [{ jump, from, to }];
  });
  const arcs = [...new Map(links.map(link => [`${link.jump.from}:${link.jump.to}`, link] as const)).values()];
  const top = PAD + (arcs.length > 0 ? JUMP_LANE : 0);
  const boxes: FlowBox[] = [];
  const arrows: FlowArrow[] = [];

  ordered.forEach((stage, column) => {
    const x = columnX(column);
    const text = firstJournalLine(stage);
    const endings = questEndings().filter(ending => hasFlag(stage, ending.flag.bit));
    const badges = [
      ...(text ? ['Has journal text'] : []),
      ...(objectiveNumbers.has(stage.index) ? ['Has objective'] : []),
      ...endings.map(ending => ending.badge),
    ];
    const id = stageId(stage.index);
    const state: FlowState = isProblemStage(stage, objectiveNumbers) ? 'problem' : endings.length > 0 ? 'ending' : 'ok';
    boxes.push({
      id, kind: 'stage', stageIndex: stage.index, x, y: top, width: BOX_WIDTH, height: STAGE_HEIGHT, text, badges, state,
    });

    const endWidth = (BOX_WIDTH - END_GAP_X * (endings.length - 1)) / endings.length;
    endings.forEach((ending, at) => {
      const endBox: FlowBox = {
        id: `end:${stage.index}:${ending.flag.bit}`,
        kind: 'end',
        stageIndex: stage.index,
        x: x + at * (endWidth + END_GAP_X),
        y: top + STAGE_HEIGHT + END_GAP_Y,
        width: endWidth,
        height: END_HEIGHT,
        text: ending.flag.label,
        badges: [],
        state: 'ending',
      };
      boxes.push(endBox);
      arrows.push({
        id: `ends:${stage.index}:${ending.flag.bit}`,
        kind: 'ends',
        from: id,
        to: endBox.id,
        title: `Stage ${stage.index} ends the quest here (${ending.flag.label})`,
        x1: x + BOX_WIDTH / 2,
        y1: top + STAGE_HEIGHT,
        x2: endBox.x + endWidth / 2,
        y2: endBox.y,
      });
    });

    const next = ordered[column + 1];
    if (endings.length === 0 && next) {
      arrows.push({
        id: `next:${stage.index}:${next.index}`,
        kind: 'next',
        from: id,
        to: stageId(next.index),
        title: `Next in number order: stage ${stage.index} to stage ${next.index}`,
        x1: x + BOX_WIDTH,
        y1: top + STAGE_HEIGHT / 2,
        x2: columnX(column + 1),
        y2: top + STAGE_HEIGHT / 2,
      });
    }
  });

  for (const { jump, from, to } of arcs) {
    const bow = to > from ? ARC_BOW : -ARC_BOW;
    arrows.push({
      id: `jump:${jump.from}:${jump.to}`,
      kind: 'jump',
      from: stageId(jump.from),
      to: stageId(jump.to),
      title: `Script jump: stage ${jump.from} sets stage ${jump.to}`,
      x1: from,
      y1: top,
      x2: to,
      y2: top,
      d: `M${from} ${top} C${from + bow} ${top - JUMP_LANE} ${to + bow} ${top - JUMP_LANE} ${to} ${top}`,
    });
  }

  return {
    boxes,
    arrows,
    width: Math.max(0, ...boxes.map(box => box.x + box.width)) + PAD,
    height: Math.max(0, ...boxes.map(box => box.y + box.height)) + PAD,
  };
}

const EMPTY_ENTRY: StageLogEntry = { logText: '', note: '', flags: 0 };

export function nextStageNumber(stages: QuestStage[], after: number): number {
  const used = new Set(stages.map(stage => stage.index));
  const plusTen = after + 10;
  if (!used.has(plusTen)) return plusTen;
  const following = stages.map(stage => stage.index).filter(index => index > after).sort((a, b) => a - b)[0];
  if (following !== undefined) {
    const middle = Math.floor((after + following) / 2);
    if (middle > after && !used.has(middle)) return middle;
  }
  return stages.reduce((highest, stage) => Math.max(highest, stage.index), 0) + 10;
}

export function addStageAfter(stages: QuestStage[], after: number): QuestStage[] {
  const index = nextStageNumber(stages, after);
  return [...stages, { index, flags: 0, logEntries: [] }].sort((a, b) => a.index - b.index);
}

export function removeStage(stages: QuestStage[], index: number): QuestStage[] {
  return stages.filter(stage => stage.index !== index);
}

function editEntry(entries: StageLogEntry[], at: number, change: (entry: StageLogEntry) => StageLogEntry): StageLogEntry[] {
  const list = entries.length === 0 ? [EMPTY_ENTRY] : entries;
  return list.map((entry, i) => (i === at ? change(entry) : entry));
}

function editStage(stages: QuestStage[], index: number, change: (stage: QuestStage) => QuestStage): QuestStage[] {
  return stages.map(stage => (stage.index === index ? change(stage) : stage));
}

export function setStageText(stages: QuestStage[], index: number, text: string): QuestStage[] {
  return editStage(stages, index, stage => ({
    ...stage,
    logEntries: editEntry(stage.logEntries, journalEntryIndex(stage), entry => ({ ...entry, logText: text })),
  }));
}

function clearOutcome(entries: StageLogEntry[], bit: number): StageLogEntry[] {
  return entries.flatMap(entry => {
    const cleared = { ...entry, flags: toggleBit(entry.flags, bit, false) };
    const emptied = (entry.flags & bit) !== 0 && cleared.flags === 0 && cleared.logText === '' && cleared.note === ''
      && (cleared.conditions ?? []).length === 0 && cleared.conditionsUnreadable !== true && cleared.native === undefined;
    return emptied ? [] : [cleared];
  });
}

export function setOutcome(stages: QuestStage[], index: number, bit: number, on: boolean): QuestStage[] {
  return editStage(stages, index, stage => ({
    ...stage,
    logEntries: on
      ? editEntry(stage.logEntries, 0, entry => ({ ...entry, flags: toggleBit(entry.flags, bit, true) }))
      : clearOutcome(stage.logEntries, bit),
  }));
}

export interface FragmentScript {
  name: string;
  parses: boolean | null;
}

export interface FragmentRead {
  jumps: StageJump[];
  scripts: FragmentScript[];
}

export type ScopeKind = 'quest' | 'dialogue' | 'scene';
export type QuestScope = Map<string, ScopeKind>;

export interface QuestSnapshot {
  stages: QuestStage[];
  objectives: QuestObjective[];
  aliases: QuestAlias[];
  jumps: StageJump[];
  fragmentScripts: FragmentScript[] | null;
}

export interface FragmentBinding {
  stage: number;
  function: string;
  fragmentScript: string;
}

const unwrap = (raw: string | object): unknown => (typeof raw === 'string' ? JSON.parse(raw) : raw);

const CODE_TOKEN = /"(?:\\.|[^"\\\n])*"|;\/[\s\S]*?(?:\/;|$)|;[^\n]*/g;
const FUNCTION_BODY = /\bFunction\s+(\w+)\s*\([^)]*\)(?![^\n]*\bnative\b)([\s\S]*?)\bEndFunction\b/gi;
const SET_STAGE = /\b(?:SetStage|SetCurrentStageID)\s*\(\s*(\d+)\s*\)/gi;

function functionBodies(source: string): Map<string, string> {
  const code = source.replace(CODE_TOKEN, token => (token.startsWith('"') ? `"${' '.repeat(token.length - 2)}"` : ''));
  const bodies = new Map<string, string>();
  for (const match of code.matchAll(FUNCTION_BODY)) bodies.set(match[1].toLowerCase(), match[2]);
  return bodies;
}

export function parseStageJumps(bindings: FragmentBinding[], sourceByScript: Map<string, string>): StageJump[] {
  const jumps: StageJump[] = [];
  for (const binding of bindings) {
    const source = sourceByScript.get(binding.fragmentScript);
    const body = source === undefined ? undefined : functionBodies(source).get(binding.function.toLowerCase());
    if (body === undefined) continue;
    for (const match of body.matchAll(SET_STAGE)) {
      jumps.push({ from: binding.stage, to: Number(match[1]), function: binding.function });
    }
  }
  return jumps;
}

interface ScriptRead {
  source: string;
  parses: boolean | null;
}

async function readScript(b: Backend, scriptName: string, importsDirectory?: string): Promise<ScriptRead> {
  try {
    const script = unwrap(await b.GetQuestScript(scriptName, importsDirectory)) as { source?: unknown; parses?: unknown } | null;
    const source = script?.source;
    const parses = script?.parses;
    return {
      source: typeof source === 'string' ? source : '',
      parses: typeof parses === 'boolean' ? parses : null,
    };
  } catch {
    return { source: '', parses: null };
  }
}

export async function readFragments(b: Backend, plugin: string, formKey: string,
                                    importsDirectory?: string): Promise<FragmentRead> {
  const bindings = unwrap(await b.GetQuestFragments(plugin, formKey)) as FragmentBinding[];
  const names = [...new Set(bindings.map(binding => binding.fragmentScript))];
  const reads = new Map(await Promise.all(
    names.map(async name => [name, await readScript(b, name, importsDirectory)] as const)));
  return {
    jumps: parseStageJumps(bindings, new Map([...reads].map(([name, read]) => [name, read.source] as const))),
    scripts: names.map(name => ({ name, parses: reads.get(name)?.parses ?? null })),
  };
}

interface DialogueRows {
  branches?: { formKey: string }[];
  topics?: { formKey: string; infos?: { formKey: string }[] }[];
}

interface ReferenceRow {
  Plugin?: string;
  FormKey?: string;
  Type?: string;
  plugin?: string;
  formKey?: string;
  subrecord?: string;
}

// Constraint: the Rust host sends no record type, so a PNAM hit is only a candidate until GetScene confirms its parent quest.
function sceneCandidates(rows: ReferenceRow[], plugin: string): string[] {
  const wanted = normalizeFormKey(plugin);
  return rows
    .filter(row => (row.Type ? row.Type === 'SCEN' : row.subrecord === 'PNAM') && normalizeFormKey(row.Plugin ?? row.plugin ?? '') === wanted)
    .map(row => row.FormKey ?? row.formKey ?? '');
}

export async function readQuestScope(b: Backend, plugin: string, formKey: string): Promise<QuestScope> {
  const scope: QuestScope = new Map<string, ScopeKind>([[normalizeFormKey(formKey), 'quest']]);
  const dialogue = unwrap(await b.GetDialogue(plugin, formKey)) as DialogueRows;
  const topics = dialogue.topics ?? [];
  for (const row of [...(dialogue.branches ?? []), ...topics, ...topics.flatMap(topic => topic.infos ?? [])]) {
    scope.set(normalizeFormKey(row.formKey), 'dialogue');
  }
  const references = unwrap(await b.GetReferencedBy(formKey)) as ReferenceRow[];
  const parents = await Promise.all(sceneCandidates(references, plugin).map(async sceneKey => ({
    sceneKey,
    parent: await b.GetScene(plugin, sceneKey).then(
      scene => (unwrap(scene) as { parentQuest?: string | null } | null)?.parentQuest, () => null),
  })));
  for (const { sceneKey, parent } of parents) {
    if (parent && normalizeFormKey(parent) === normalizeFormKey(formKey)) scope.set(normalizeFormKey(sceneKey), 'scene');
  }
  return scope;
}

export async function readQuest(b: Backend, plugin: string, formKey: string): Promise<QuestSnapshot> {
  const context = { language: stringsLanguage() };
  const [stages, objectives, aliases, fragments] = await Promise.all([
    b.GetQuestStages(plugin, formKey, context),
    b.GetQuestObjectives(plugin, formKey, context),
    b.GetQuestAliases(plugin, formKey),
    readFragments(b, plugin, formKey).catch((): FragmentRead | null => null),
  ]);
  return {
    stages: parseStages(unwrap(stages)),
    objectives: parseObjectives(unwrap(objectives)),
    aliases: parseAliases(unwrap(aliases)),
    jumps: fragments?.jumps ?? [],
    fragmentScripts: fragments?.scripts ?? null,
  };
}

export const writeStages = (b: Backend, plugin: string, formKey: string, stages: QuestStage[]) =>
  b.SetQuestStages(plugin, formKey, stagesJson(stages));

export const writeObjectives = (b: Backend, plugin: string, formKey: string, objectives: QuestObjective[]) =>
  b.SetQuestObjectives(plugin, formKey, objectivesJson(objectives));

export const writeAliases = (b: Backend, plugin: string, formKey: string, aliases: QuestAlias[]) =>
  b.SetQuestAliases(plugin, formKey, aliasesJson(aliases));

export type CheckSeverity = 'error' | 'warning' | 'info';
export type CheckPane = 'stages' | 'objectives' | 'aliases' | 'fragments';

export interface CheckFinding {
  severity: CheckSeverity;
  message: string;
  area: string;
  pane?: CheckPane;
  stage?: number;
  record?: string;
  detail?: string;
}

export interface CheckRow {
  Code?: string;
  Detail?: string;
  Severity?: string;
  Plugin?: string;
  FormKey?: string;
  Subrecord?: string;
  Target?: string;
  Message?: string;
}

export const CHECK_LIMIT = 5000;

export const PANE_HEADINGS: Record<CheckPane, string> = {
  stages: 'quest-stages-title',
  objectives: 'quest-objectives-title',
  aliases: 'quest-aliases-title',
  fragments: 'quest-fragments-title',
};

export const PANE_AREAS: Record<CheckPane, string> = {
  stages: 'Stages',
  objectives: 'Objectives',
  aliases: 'Aliases',
  fragments: 'Fragments',
};

const UNREADABLE = 'The game record check returned a result the editor could not read.';
const TRUNCATED = 'The game record check stopped at its row limit, so this list may be missing problems.';

const FRIENDLY_CODES: Partial<Record<string, string>> = {
  unsupported_vmad_property: 'A script property uses a type this editor cannot check.',
};

const SUBRECORD_PANES: Partial<Record<string, CheckPane>> = {
  INDX: 'stages',
  QSDT: 'stages',
  QOBJ: 'objectives',
  QSTA: 'objectives',
  ALST: 'aliases',
  ALID: 'aliases',
  ALFR: 'aliases',
  ALFL: 'aliases',
  VMAD: 'fragments',
};

const KIND_AREAS: Record<ScopeKind, string> = {
  quest: 'Quest record',
  dialogue: 'Dialogue record',
  scene: 'Scene record',
};

const SEVERITY_ORDER: Record<CheckSeverity, number> = { error: 0, warning: 1, info: 2 };

const finding = (severity: CheckSeverity, message: string, area: string, pane?: CheckPane, stage?: number): CheckFinding =>
  ({ severity, message, area, pane, stage });

export function localFindings(snapshot: QuestSnapshot): CheckFinding[] {
  const objectiveNumbers = new Set(snapshot.objectives.map(objective => objective.index));
  const stageNumbers = new Set(snapshot.stages.map(stage => stage.index));
  const aliasIds = new Set(snapshot.aliases.map(alias => alias.id));
  const findings: CheckFinding[] = [];

  if (snapshot.stages.length > 0 && !snapshot.stages.some(stage => LOG_ENTRY_FLAG_OPTIONS.some(option => hasFlag(stage, option.bit)))) {
    findings.push(finding('warning', 'No stage completes or fails the quest, so the quest can never finish.', PANE_AREAS.stages, 'stages'));
  }
  for (const stage of snapshot.stages) {
    if (isProblemStage(stage, objectiveNumbers)) {
      findings.push(finding('warning', `Stage ${stage.index} has no journal text and no objective with its number.`,
        `Stage ${stage.index}`, 'stages', stage.index));
    }
  }
  for (const number of duplicateNumbers(snapshot.stages.map(stage => stage.index))) {
    findings.push(finding('error', `Two or more stages use the number ${number}.`, `Stage ${number}`, 'stages', number));
  }
  for (const objective of snapshot.objectives) {
    if (!stageNumbers.has(objective.index)) {
      findings.push(finding('warning', `Objective ${objective.index} has no stage with the same number.`,
        `Objective ${objective.index}`, 'objectives'));
    }
    for (const alias of new Set(objective.targets.map(target => target.alias).filter(id => !aliasIds.has(id)))) {
      findings.push(finding('error', `Objective ${objective.index} points at alias ${alias}, which does not exist.`,
        `Objective ${objective.index}`, 'objectives'));
    }
  }
  const missingJumps = new Map(snapshot.jumps
    .filter(jump => !stageNumbers.has(jump.to))
    .map(jump => [`${jump.from}:${jump.to}`, jump] as const));
  for (const jump of missingJumps.values()) {
    findings.push(finding('error', `Stage ${jump.from} sets stage ${jump.to}, which does not exist.`, PANE_AREAS.fragments, 'fragments'));
  }
  if (snapshot.fragmentScripts === null) {
    findings.push(finding('info', 'The fragment scripts could not be read, so script jumps and script errors were not checked.',
      PANE_AREAS.fragments, 'fragments'));
  }
  for (const script of snapshot.fragmentScripts ?? []) {
    if (script.parses === false) {
      findings.push(finding('error', `Fragment script ${script.name} has syntax errors, so the game cannot compile it.`,
        PANE_AREAS.fragments, 'fragments'));
    } else if (script.parses === null) {
      findings.push(finding('info', `Fragment script ${script.name} could not be read, so it was not checked.`,
        PANE_AREAS.fragments, 'fragments'));
    }
  }
  return findings;
}

export function nativeFindings(rows: CheckRow[], scope: QuestScope): CheckFinding[] {
  return rows.flatMap((row): CheckFinding[] => {
    const code = row.Code ?? '';
    const detail = JSON.stringify(row, null, 2);
    if (code === 'results_truncated') return [{ severity: 'warning', message: TRUNCATED, area: 'Whole check', detail }];
    const kind = scope.get(normalizeFormKey(row.FormKey ?? ''));
    if (kind === undefined) return [];
    const pane = kind === 'quest' ? SUBRECORD_PANES[row.Subrecord ?? ''] : undefined;
    return [{
      severity: row.Severity === 'error' ? 'error' : 'warning',
      message: FRIENDLY_CODES[code] ?? (row.Message || code),
      area: pane ? PANE_AREAS[pane] : KIND_AREAS[kind],
      pane,
      record: kind === 'quest' ? undefined : row.FormKey,
      detail,
    }];
  });
}

const parseJson = (raw: string): unknown => {
  try {
    return JSON.parse(raw);
  } catch {
    throw new Error(UNREADABLE);
  }
};

export function parseCheckRows(raw: string | object): CheckRow[] {
  const rows = typeof raw === 'string' ? parseJson(raw) : raw;
  if (!Array.isArray(rows) || rows.some(row => typeof row !== 'object' || row === null)) throw new Error(UNREADABLE);
  return rows as CheckRow[];
}

export function sortFindings(findings: CheckFinding[]): CheckFinding[] {
  return [...findings].sort((a, b) => SEVERITY_ORDER[a.severity] - SEVERITY_ORDER[b.severity]);
}

export const plural = (count: number, word: string) =>
  `${count} ${word}${count === 1 ? '' : word.endsWith('s') ? 'es' : 's'}`;

export type ActionKind = 'display' | 'complete' | 'stage' | 'code';

export interface FragmentAction { kind: ActionKind; value: number; code?: string; kmyQuest?: string; }

export const wireAction = (action: FragmentAction) => {
  if (action.kind !== 'code') return { kind: action.kind, value: action.value };
  const kmyQuest = (action.kmyQuest ?? '').trim();
  return kmyQuest ? { kind: 'code', code: action.code ?? '', kmyQuest } : { kind: 'code', code: action.code ?? '' };
};

export interface FragmentArgs {
  stage: number;
  entry: number;
  scriptName: string;
  outputDir: string;
  importsDir: string;
  actions: FragmentAction[];
}

export const EMPTY_FORM: FragmentArgs = { stage: 0, entry: 0, scriptName: '', outputDir: '', importsDir: '', actions: [{ kind: 'stage', value: 0 }] };
