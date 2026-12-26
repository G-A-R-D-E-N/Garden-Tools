import type { Backend } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { HelpTopic } from '../help/helpTopic';
import { aliasesJson, objectivesJson, stagesJson, type AliasKind, type QuestAlias, type QuestObjective, type QuestStage } from '../quest/questModel';

export interface PluginQuestion { id: 'plugin'; kind: 'plugin'; label: string; help: string; }
export interface TextQuestion { id: string; kind: 'text'; label: string; help: string; placeholder?: string; }
export interface RecordQuestion { id: string; kind: 'record'; label: string; help: string; recordType: string; }
export type TemplateQuestion = TextQuestion | RecordQuestion;
export type WizardStep = PluginQuestion | TemplateQuestion;

export interface TemplateStage { index: number; journal: string; completes?: boolean; fails?: boolean; }
export interface TemplateObjective { index: number; text: string; targets: string[]; }
export interface TemplateAlias { slot: string; name: string; kind: AliasKind; }
export interface TemplateSceneAction { kind: 'dialogue'; phase: number; actor: string; }
export interface TemplateScene { phases: string[]; actors: string[]; actions: TemplateSceneAction[]; }
export interface TemplateDialogue { topic: string; replies: string[]; }
export interface TemplateChoice { prompt: string; reply: string; setsStage: number; }
export interface TemplateChoices { speaker: string; fromStage: number; toStage: number; options: TemplateChoice[]; }

export interface QuestTemplate {
  id: string;
  title: string;
  summary: string;
  questions: TemplateQuestion[];
  stages: TemplateStage[];
  objectives: TemplateObjective[];
  aliases: TemplateAlias[];
  scene?: TemplateScene;
  dialogue?: TemplateDialogue;
  choices?: TemplateChoices;
}

export const CHOICE_TWO_ENDINGS: QuestTemplate = {
  id: 'choice-two-endings',
  title: 'Choice with two endings',
  summary: 'Hear a choice from the quest giver, make it, and see one of two endings.',
  questions: [
    { id: 'name', kind: 'text', label: 'What is the quest\'s internal name?', help: 'wizard-name', placeholder: 'The Raider Deal' },
    { id: 'questGiver', kind: 'record', label: 'Who gives the quest?', help: 'wizard-quest-giver', recordType: 'NPC_' },
    { id: 'optionA', kind: 'text', label: 'What is the first choice?', help: 'wizard-option-a', placeholder: 'Spare the raiders' },
    { id: 'optionB', kind: 'text', label: 'What is the second choice?', help: 'wizard-option-b', placeholder: 'Hand the raiders over' },
    { id: 'reward', kind: 'text', label: 'What does the player get for the first choice?', help: 'wizard-reward', placeholder: '50 caps' },
    { id: 'rewardB', kind: 'text', label: 'What does the player get for the second choice?', help: 'wizard-reward-b', placeholder: '20 caps' },
  ],
  stages: [
    { index: 10, journal: 'Talk to {questGiver} to hear your choice.' },
    { index: 20, journal: 'Decide between two options: {optionA} or {optionB}.' },
    { index: 30, journal: 'You chose: {optionA}. Reward: {reward}.', completes: true },
    { index: 40, journal: 'You chose: {optionB}. Reward: {rewardB}.', completes: true },
  ],
  objectives: [
    { index: 10, text: 'Talk to {questGiver}', targets: ['questGiver'] },
    { index: 20, text: 'Choose: {optionA} or {optionB}', targets: ['questGiver'] },
  ],
  aliases: [
    { slot: 'questGiver', name: 'QuestGiver', kind: 'reference' },
  ],
  choices: {
    speaker: 'questGiver',
    fromStage: 10,
    toStage: 20,
    options: [
      { prompt: '{optionA}', reply: 'Then it is done. Your reward is {reward}.', setsStage: 30 },
      { prompt: '{optionB}', reply: 'Then it is done. Your reward is {rewardB}.', setsStage: 40 },
    ],
  },
};

export const ESCORT: QuestTemplate = {
  id: 'escort',
  title: 'Escort',
  summary: 'Walk a named character to a place, then report back for the reward.',
  questions: [
    { id: 'name', kind: 'text', label: 'What is the quest\'s internal name?', help: 'wizard-name', placeholder: 'Safe Passage' },
    { id: 'questGiver', kind: 'record', label: 'Who gives the quest?', help: 'wizard-quest-giver', recordType: 'NPC_' },
    { id: 'escortee', kind: 'record', label: 'Who does the player escort?', help: 'wizard-escortee', recordType: 'NPC_' },
    { id: 'destination', kind: 'record', label: 'Where does the escortee go?', help: 'wizard-destination', recordType: 'LCTN' },
    { id: 'reward', kind: 'text', label: 'What does the player get as a reward?', help: 'wizard-reward', placeholder: '50 caps' },
  ],
  stages: [
    { index: 10, journal: 'Find {escortee} and agree to take them to {destination}.' },
    { index: 20, journal: 'Take {escortee} to {destination}.' },
    { index: 30, journal: '{escortee} reached {destination}. Report to {questGiver} for your reward: {reward}.' },
    { index: 40, journal: 'You reported to {questGiver}. Reward: {reward}.', completes: true },
    { index: 90, journal: '{escortee} died. The quest failed.', fails: true },
  ],
  objectives: [
    { index: 10, text: 'Find {escortee}', targets: ['escortee'] },
    { index: 20, text: 'Take {escortee} to {destination}', targets: ['destination'] },
    { index: 30, text: 'Report to {questGiver}', targets: ['questGiver'] },
  ],
  aliases: [
    { slot: 'questGiver', name: 'QuestGiver', kind: 'reference' },
    { slot: 'escortee', name: 'Escortee', kind: 'reference' },
    { slot: 'destination', name: 'Destination', kind: 'location' },
  ],
  scene: {
    phases: ['Meet', 'Walk', 'Arrive'],
    actors: ['escortee'],
    actions: [{ kind: 'dialogue', phase: 0, actor: 'escortee' }],
  },
  dialogue: {
    topic: 'Do you need an escort to {destination}?',
    replies: ['Yes. I will walk with you to {destination}.', 'Stay close, and do not let me get hurt.'],
  },
};

export const FETCH_AN_ITEM: QuestTemplate = {
  id: 'fetch-an-item',
  title: 'Fetch an item',
  summary: 'Go to a place, pick up an item, and bring it back to the quest giver.',
  questions: [
    { id: 'name', kind: 'text', label: 'What is the quest\'s internal name?', help: 'wizard-name', placeholder: 'The Lost Locket' },
    { id: 'questGiver', kind: 'record', label: 'Who gives the quest?', help: 'wizard-quest-giver', recordType: 'NPC_' },
    { id: 'location', kind: 'record', label: 'Where is the item?', help: 'wizard-location', recordType: 'LCTN' },
    { id: 'item', kind: 'record', label: 'Which item does the player fetch?', help: 'wizard-item', recordType: 'MISC' },
    { id: 'reward', kind: 'text', label: 'What does the player get as a reward?', help: 'wizard-reward', placeholder: '50 caps' },
  ],
  stages: [
    { index: 10, journal: 'Go to {location} and find {item}.' },
    { index: 20, journal: 'You found {item}. Take it back to {questGiver}.' },
    { index: 30, journal: 'You gave {item} to {questGiver}. Reward: {reward}.', completes: true },
  ],
  objectives: [
    { index: 10, text: 'Find {item} at {location}', targets: ['location'] },
    { index: 20, text: 'Return {item} to {questGiver}', targets: ['questGiver'] },
  ],
  aliases: [
    { slot: 'questGiver', name: 'QuestGiver', kind: 'reference' },
    { slot: 'item', name: 'Item', kind: 'reference' },
    { slot: 'location', name: 'Location', kind: 'location' },
  ],
};

export const KILL_A_TARGET: QuestTemplate = {
  id: 'kill-a-target',
  title: 'Kill a target',
  summary: 'Go to a place, find a named enemy, defeat them, and report back to the quest giver.',
  questions: [
    { id: 'name', kind: 'text', label: 'What is the quest\'s internal name?', help: 'wizard-name', placeholder: 'Mill Bandit' },
    { id: 'questGiver', kind: 'record', label: 'Who gives the quest?', help: 'wizard-quest-giver', recordType: 'NPC_' },
    { id: 'target', kind: 'record', label: 'Which enemy does the player defeat?', help: 'wizard-target', recordType: 'NPC_' },
    { id: 'location', kind: 'record', label: 'Where is the enemy?', help: 'wizard-target-location', recordType: 'LCTN' },
    { id: 'reward', kind: 'text', label: 'What does the player get as a reward?', help: 'wizard-reward', placeholder: '50 caps' },
  ],
  stages: [
    { index: 10, journal: 'Go to {location} and find {target}.' },
    { index: 20, journal: 'You defeated {target}. Report back to {questGiver}.' },
    { index: 30, journal: 'You reported to {questGiver}. Reward: {reward}.', completes: true },
  ],
  objectives: [
    { index: 10, text: 'Find {target} at {location}', targets: ['location', 'target'] },
    { index: 20, text: 'Report back to {questGiver}', targets: ['questGiver'] },
  ],
  aliases: [
    { slot: 'questGiver', name: 'QuestGiver', kind: 'reference' },
    { slot: 'target', name: 'Target', kind: 'reference' },
    { slot: 'location', name: 'Location', kind: 'location' },
  ],
};

export const TALK_TO_SOMEONE: QuestTemplate = {
  id: 'talk-to-someone',
  title: 'Talk to someone',
  summary: 'Find a named person, speak with them, and get your reward.',
  questions: [
    { id: 'name', kind: 'text', label: 'What is the quest\'s internal name?', help: 'wizard-name', placeholder: 'The Old Friend' },
    { id: 'person', kind: 'record', label: 'Who does the player talk to?', help: 'wizard-person', recordType: 'NPC_' },
    { id: 'location', kind: 'record', label: 'Where does the player find them?', help: 'wizard-person-location', recordType: 'LCTN' },
    { id: 'reward', kind: 'text', label: 'What does the player get as a reward?', help: 'wizard-reward', placeholder: '50 caps' },
  ],
  stages: [
    { index: 10, journal: 'Find {person} at {location} and talk to them.' },
    { index: 20, journal: 'You talked to {person}. Reward: {reward}.', completes: true },
  ],
  objectives: [
    { index: 10, text: 'Talk to {person} at {location}', targets: ['person', 'location'] },
  ],
  aliases: [
    { slot: 'person', name: 'Person', kind: 'reference' },
    { slot: 'location', name: 'Location', kind: 'location' },
  ],
  scene: {
    phases: ['Meet', 'Talk'],
    actors: ['person'],
    actions: [{ kind: 'dialogue', phase: 1, actor: 'person' }],
  },
  dialogue: {
    topic: 'Are you {person}? I was sent to speak with you.',
    replies: ['I have been waiting for you at {location}.', 'Thanks for coming. Your reward is {reward}.'],
  },
};

export const QUEST_TEMPLATES: readonly QuestTemplate[] = [FETCH_AN_ITEM, KILL_A_TARGET, TALK_TO_SOMEONE, ESCORT, CHOICE_TWO_ENDINGS];

export const NEW_RECORD = '$newQuest';

export type Answers = Record<string, string>;
export type FormKeys = Record<string, string>;
export type BackendMethod = 'CreateRecord' | 'SetField' | 'SetQuestStages' | 'SetQuestObjectives' | 'SetQuestAliases'
  | 'CreateScene' | 'AddScenePhase' | 'AddSceneActor' | 'SetSceneActor' | 'AddSceneAction' | 'SetSceneAction'
  | 'CreateDialogueBranch' | 'CreateDialogueTopic' | 'CreateInfo' | 'SetDialogueBranchStart';
export interface BackendCall { method: BackendMethod; args: unknown[]; produces?: string; }
export interface QuestRun { formKey: string | null; made: Map<string, string>; }

const RUN_WHEN_STAGE_STARTS = 0x02;
const START_GAME_ENABLED = '1';
const FILL_BY_RECORD_TYPE: Record<string, { alias: AliasKind; key: string }> = {
  NPC_: { alias: 'reference', key: 'uniqueActor' },
  LCTN: { alias: 'location', key: 'specificLocation' },
  MISC: { alias: 'reference', key: 'createReference' },
};

export const fill = (text: string, answers: Answers): string => text.replace(/\{(\w+)\}/g, (_, key: string) => {
  const value = answers[key];
  if (value === undefined || value.trim() === '') throw new Error(`No answer for {${key}}.`);
  return value.trim();
});

export const editorIdFrom = (name: string): string => name.trim().replace(/[^A-Za-z0-9]+/g, '_').replace(/^_|_$/g, '');

export const questNameError = (name: string): string | null => {
  const editorId = editorIdFrom(name);
  if (!editorId) return 'The quest name needs at least one letter or number.';
  if (/^\d/.test(editorId)) return 'The quest name cannot start with a number.';
  return null;
};

export const aliasIndex = (template: QuestTemplate, slot: string): number => {
  const index = template.aliases.findIndex(alias => alias.slot === slot);
  if (index < 0) throw new Error(`Template ${template.id} has no alias slot ${slot}.`);
  return index;
};

const locationAliasId = (template: QuestTemplate): number | undefined => {
  const index = template.aliases.findIndex(alias => alias.kind === 'location');
  return index < 0 ? undefined : index;
};

const fillRule = (template: QuestTemplate, slot: string) => {
  const question = template.questions.find(item => item.id === slot);
  const alias = template.aliases.find(item => item.slot === slot);
  if (question?.kind !== 'record' || alias === undefined) return undefined;
  const rule = FILL_BY_RECORD_TYPE[question.recordType];
  if (!rule || rule.alias !== alias.kind) return undefined;
  if (rule.key === 'createReference' && locationAliasId(template) === undefined) return undefined;
  return rule;
};

export const isLinked = (template: QuestTemplate, slot: string): boolean => fillRule(template, slot) !== undefined;

const linkFill = (template: QuestTemplate, slot: string, formKeys: FormKeys): Record<string, unknown> | undefined => {
  const rule = fillRule(template, slot);
  if (!rule) return undefined;
  const formKey = formKeys[slot];
  if (!formKey) throw new Error(`No record was picked for {${slot}}.`);
  if (rule.key === 'createReference') {
    return { createReference: { object: formKey, alias: locationAliasId(template), create: 'At' } };
  }
  return { [rule.key]: formKey };
};

export function buildQuestCalls(template: QuestTemplate, answers: Answers, formKeys: FormKeys): BackendCall[] {
  const plugin = answers.plugin;
  const stages: QuestStage[] = template.stages.map((stage, position) => ({
    index: stage.index,
    flags: position === 0 ? RUN_WHEN_STAGE_STARTS : 0,
    logEntries: [{ logText: fill(stage.journal, answers), note: '', flags: stage.completes ? 1 : stage.fails ? 2 : 0 }],
  }));
  const objectives: QuestObjective[] = template.objectives.map(objective => ({
    index: objective.index,
    flags: 0,
    displayText: fill(objective.text, answers),
    targets: objective.targets.map(slot => {
      const alias = aliasIndex(template, slot);
      return { alias, aliasName: template.aliases[alias].name, flags: 0 };
    }),
  }));
  const aliases: QuestAlias[] = template.aliases.map((alias, id) => ({
    id, kind: alias.kind, name: alias.name, flags: null, collectionEntries: [],
    fill: linkFill(template, alias.slot, formKeys),
  }));
  const problem = questNameError(answers.name);
  if (problem) throw new Error(problem);
  return [
    { method: 'CreateRecord', args: [plugin, 'QUST', { schema: true, editorId: editorIdFrom(answers.name) }] },
    { method: 'SetQuestStages', args: [plugin, NEW_RECORD, stagesJson(stages)] },
    { method: 'SetQuestAliases', args: [plugin, NEW_RECORD, aliasesJson(aliases)] },
    { method: 'SetQuestObjectives', args: [plugin, NEW_RECORD, objectivesJson(objectives)] },
  ];
}

export function startGameCall(plugin: string): BackendCall {
  return { method: 'SetField', args: [plugin, NEW_RECORD, 'QUST\\Flags', START_GAME_ENABLED] };
}

const createdKey = (raw: unknown): string | undefined =>
  ((typeof raw === 'string' ? JSON.parse(raw) : raw) as { formKey?: string } | null)?.formKey;

const resolveArg = (value: unknown, run: QuestRun): unknown => {
  if (typeof value === 'string') {
    if (value === NEW_RECORD) return run.formKey;
    return run.made.get(value) ?? value;
  }
  if (Array.isArray(value)) return value.map(item => resolveArg(item, run));
  if (value !== null && typeof value === 'object' && Object.getPrototypeOf(value) === Object.prototype) {
    return Object.fromEntries(Object.entries(value).map(([key, item]) => [key, resolveArg(item, run)]));
  }
  return value;
};

export const madeRecordKeys = (run: QuestRun): string[] => [
  ...[...run.made.values()].reverse(),
  ...(run.formKey ? [run.formKey] : []),
];

export interface DeleteOutcome { remaining: string[]; error: string | null; }

export async function deleteMadeRecords(b: Backend, plugin: string, keys: string[]): Promise<DeleteOutcome> {
  let pending = keys;
  let error: string | null = null;
  while (pending.length > 0) {
    const stuck: string[] = [];
    let progressed = false;
    error = null;
    for (const key of pending) {
      try {
        await b.DeleteRecord(plugin, key);
        progressed = true;
      } catch (e) {
        stuck.push(key);
        error = errorText(e);
      }
    }
    if (!progressed) break;
    pending = stuck;
  }
  return { remaining: pending, error };
}

export async function runQuestCalls(b: Backend, calls: BackendCall[], run: QuestRun): Promise<void> {
  for (const call of calls) {
    const args = call.args.map(arg => resolveArg(arg, run));
    const send = b[call.method] as unknown as (...params: unknown[]) => Promise<unknown>;
    const raw = await send.apply(b, args);
    if (call.method === 'CreateRecord') {
      const formKey = createdKey(raw);
      if (!formKey) throw new Error('The game did not confirm that the quest was made.');
      run.formKey = formKey;
    } else if (call.produces) {
      const formKey = createdKey(raw);
      if (!formKey) throw new Error('The game did not confirm that the scene or dialogue was made.');
      run.made.set(call.produces, formKey);
    }
  }
}

export const NEW_SCENE = '$newScene';
export const NEW_BRANCH = '$newBranch';
export const NEW_TOPIC = '$newTopic';

const SCENE_ACTION_TYPE: Record<TemplateSceneAction['kind'], number> = { dialogue: 0 };
const TOPIC_PRIORITY = 50;

function buildChoiceCalls(template: QuestTemplate, answers: Answers, formKeys: FormKeys): BackendCall[] {
  const choices: TemplateChoices | undefined = template.choices;
  if (!choices) return [];
  const giver = formKeys[choices.speaker];
  if (!giver) throw new Error(`No record was picked for {${choices.speaker}}.`);
  const plugin = answers.plugin;
  const base = editorIdFrom(answers.name);
  return choices.options.flatMap((option, i): BackendCall[] => {
    const branch = `$newChoiceBranch${i}`;
    const topic = `$newChoiceTopic${i}`;
    return [
      {
        method: 'CreateDialogueBranch',
        args: [plugin, NEW_RECORD, { editorId: `${base}_Choice${i + 1}_Branch`, category: 0, flags: 1 }],
        produces: branch,
      },
      {
        method: 'CreateDialogueTopic',
        args: [plugin, NEW_RECORD, {
          editorId: `${base}_Choice${i + 1}_Topic`, name: fill(option.prompt, answers), priority: TOPIC_PRIORITY,
          branch, category: 0, subtype: 0, subtypeName: 'CUST',
        }],
        produces: topic,
      },
      {
        method: 'CreateInfo',
        args: [plugin, topic, {
          responses: [{ text: fill(option.reply, answers) }],
          conditions: [
            { function: 'GetIsID', operator: '==', param1: giver, value: 1 },
            { function: 'GetStage', operator: '>=', param1: NEW_RECORD, value: choices.fromStage },
            { function: 'GetStage', operator: '<=', param1: NEW_RECORD, value: choices.toStage },
          ],
          setStageOnEnd: option.setsStage,
        }],
      },
      { method: 'SetDialogueBranchStart', args: [plugin, branch, topic] },
    ];
  });
}

export function buildSceneCalls(template: QuestTemplate, answers: Answers, formKeys: FormKeys): BackendCall[] {
  const { dialogue, scene } = template;
  const plugin = answers.plugin;
  const base = editorIdFrom(answers.name);
  const calls: BackendCall[] = [];
  if (dialogue) {
    calls.push(
      { method: 'CreateDialogueBranch', args: [plugin, NEW_RECORD, { editorId: `${base}_Branch` }], produces: NEW_BRANCH },
      {
        method: 'CreateDialogueTopic',
        args: [plugin, NEW_RECORD, {
          editorId: `${base}_Topic`, name: fill(dialogue.topic, answers), priority: TOPIC_PRIORITY, branch: NEW_BRANCH,
        }],
        produces: NEW_TOPIC,
      },
      { method: 'CreateInfo', args: [plugin, NEW_TOPIC, { responses: dialogue.replies.map(text => ({ text: fill(text, answers) })) }] },
    );
  }
  if (scene) {
    calls.push({ method: 'CreateScene', args: [plugin, NEW_RECORD, { editorId: `${base}_Scene` }], produces: NEW_SCENE });
    scene.phases.forEach((name, index) => calls.push({ method: 'AddScenePhase', args: [plugin, NEW_SCENE, index, { name }] }));
    scene.actors.forEach((slot, index) => calls.push(
      { method: 'AddSceneActor', args: [plugin, NEW_SCENE, index] },
      { method: 'SetSceneActor', args: [plugin, NEW_SCENE, index, { alias: aliasIndex(template, slot) }] },
    ));
    scene.actions.forEach((action, index) => calls.push(
      { method: 'AddSceneAction', args: [plugin, NEW_SCENE, index, SCENE_ACTION_TYPE[action.kind]] },
      {
        method: 'SetSceneAction',
        args: [plugin, NEW_SCENE, index, {
          actorAlias: aliasIndex(template, action.actor), startPhase: action.phase, endPhase: action.phase, topic: NEW_TOPIC,
        }],
      },
    ));
  }
  calls.push(...buildChoiceCalls(template, answers, formKeys));
  return calls;
}

export function describeSceneAndDialogue(template: QuestTemplate, answers: Answers): string[] {
  const { choices, dialogue, scene } = template;
  const lines: string[] = [];
  if (scene) {
    lines.push(`A scene with ${scene.phases.length} parts: ${scene.phases.join(', then ')}.`);
    for (const action of scene.actions) {
      lines.push(`${answers[action.actor]} speaks in the ${scene.phases[action.phase]} part.`);
    }
  }
  if (dialogue) {
    lines.push(`The player says: "${fill(dialogue.topic, answers)}"`);
    lines.push(`The reply: ${dialogue.replies.map(text => `"${fill(text, answers)}"`).join(' ')}`);
  }
  if (choices) {
    lines.push(`The player can say: ${choices.options.map(option => `"${fill(option.prompt, answers)}"`).join(' or ')}.`);
    lines.push(`${answers[choices.speaker]} answers, and each choice ends the quest at stage ${choices.options.map(option => option.setsStage).join(' or ')}.`);
  }
  return lines;
}

export function buildCreateCalls(template: QuestTemplate, answers: Answers, formKeys: FormKeys): BackendCall[] {
  return [
    ...buildQuestCalls(template, answers, formKeys),
    ...buildSceneCalls(template, answers, formKeys),
    startGameCall(answers.plugin),
  ];
}

export const WIZARD_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'wizard-plugin',
    title: 'Plugin',
    body: 'The plugin is the file the new quest is saved in. Pick a plugin that is open for editing. Nothing is written to disk until you save the plugin.',
    related: [],
  },
  {
    id: 'wizard-name',
    title: 'Internal name',
    body: 'The internal name is how the Creation Kit and scripts find this quest. It cannot have spaces, so spaces and punctuation turn into underscores: "The Lost Locket" becomes The_Lost_Locket. This is not the title the player sees.',
    related: [],
  },
  {
    id: 'wizard-quest-giver',
    title: 'Quest giver',
    body: 'The character who gives or is tied to the quest. For the Choice template this character offers the two choices in conversation. Pick an NPC from the list.',
    related: ['alias'],
  },
  {
    id: 'wizard-location',
    title: 'Location',
    body: 'The place where the player finds the item. Pick a location from the list.',
    related: ['alias'],
  },
  {
    id: 'wizard-item',
    title: 'Item',
    body: 'The item the player must bring back. Pick an item from the list. The wizard makes a new copy of the item at the location. If you already placed this item in the world with the mapper, the item will be duplicated, because the wizard\'s copy is added at the location too.',
    related: ['alias'],
  },
  {
    id: 'wizard-stage-advance',
    title: 'What advances each stage',
    body: 'The wizard makes every stage, but it does not make the player move from one stage to the next. The player stays at the first stage until a fragment, a dialogue result or a script sets the next stage. Add those in the Fragments section of the quest editor after you create the quest.',
    related: ['quest-stage'],
  },
  {
    id: 'wizard-reward',
    title: 'Reward',
    body: 'The reward the final journal line names, such as "50 caps". Writing it here does not give the player anything by itself.',
    related: ['quest-stage'],
  },
  {
    id: 'wizard-target',
    title: 'Target',
    body: 'The named enemy the player must find and defeat. Pick an NPC from the list. The quest does not put the enemy in the world, so place them at the location in the Creation Kit.',
    related: ['alias'],
  },
  {
    id: 'wizard-target-location',
    title: 'Target location',
    body: 'The place where the player finds the target. Pick a location from the list.',
    related: ['alias'],
  },
  {
    id: 'wizard-person',
    title: 'Person',
    body: 'The named character the player must find and talk to. Pick an NPC from the list.',
    related: ['alias'],
  },
  {
    id: 'wizard-person-location',
    title: 'Where to find them',
    body: 'The place where the player finds this person. Pick a location from the list.',
    related: ['alias'],
  },
  {
    id: 'wizard-escortee',
    title: 'Escortee',
    body: 'The character who walks with the player to the destination. Pick an NPC from the list. The wizard makes a failure stage for a dead escortee, but nothing triggers it yet. Trigger it with a script in the Creation Kit.',
    related: ['alias'],
  },
  {
    id: 'wizard-destination',
    title: 'Destination',
    body: 'The place the escortee must be taken to. Pick a location from the list.',
    related: ['alias'],
  },
  {
    id: 'wizard-option-a',
    title: 'First choice',
    body: 'The first line the player can pick when talking to the quest giver, worded as the player says it, such as "Spare the raiders". It also appears in the journal, which reads "You chose: Spare the raiders."',
    related: ['quest-stage', 'dialogue-topic'],
  },
  {
    id: 'wizard-option-b',
    title: 'Second choice',
    body: 'The second line the player can pick when talking to the quest giver, worded the same way as the first choice, such as "Hand the raiders over". It also appears in the journal.',
    related: ['quest-stage', 'dialogue-topic'],
  },
  {
    id: 'wizard-choices',
    title: 'Dialogue choices',
    body: 'The two lines the player can pick when talking to the quest giver. The quest giver offers them only while the quest is at a stage from the first stage up to stage 20. Picking one sets the quest to stage 30 or 40, which finishes the quest.',
    related: ['quest-stage', 'dialogue-topic'],
  },
  {
    id: 'wizard-reward-b',
    title: 'Reward for the second choice',
    body: 'The reward the final journal line names when the player makes the second choice, such as "20 caps". Writing it here does not give the player anything by itself.',
    related: ['quest-stage'],
  },
  {
    id: 'wizard-scene',
    title: 'Scene',
    body: 'A scene is a short piece of staged action: parts that play in order, and a character who takes part. The wizard makes a starter scene with the parts listed in the review. Nothing starts the scene when the quest starts, so set that in the scene editor.',
    related: ['scene-timeline'],
  },
  {
    id: 'wizard-dialogue',
    title: 'Starter dialogue',
    body: 'The line the player says and the reply the character gives. The lines use your answers, such as the character\'s name. The wizard does not attach this dialogue to a character, so set that in the dialogue editor.',
    related: ['dialogue-branch'],
  },
];
