import { useMemo } from 'react';
import type { ConditionDto, Backend } from '../../core/backend';
import type { UndoEntry } from '../useUndoStack';

export interface DialogueResponse {
  text?: string;
  textId?: number;
  scriptNotes?: string;
  emotion: string | null;
  sound: string | null;
  number: number;
  interruptPercent: number;
  cameraTargetAlias: number;
  cameraLocationAlias: number;
}

export interface DialogueFragment {
  index: number;
  script: string;
  function: string;
}

export interface DialogueInfo {
  formKey: string;
  flags: number;
  previous: string | null;
  responses: DialogueResponse[];
  conditions: ConditionDto[];
  fragments: DialogueFragment[];
}

export interface DialogueTopic {
  formKey: string;
  editorId: string;
  priority: number;
  branch: string | null;
  name?: string;
  nameId?: number;
  infos: DialogueInfo[];
}

export interface DialogueBranch {
  formKey: string;
  editorId: string;
  topic: string | null;
}

export interface DialogueData {
  branches: DialogueBranch[];
  topics: DialogueTopic[];
}

export interface LineRef {
  info: string;
  index: number;
}

export interface LineChange {
  text?: string;
  number?: number;
  emotion?: string | null;
}

export interface NewTopic {
  editorId: string;
  name: string;
  priority: number;
  branch: string | null;
}

export const REPLY_FLAGS = [
  { bit: 0x0002, label: 'Random', short: 'Random', help: 'dialogue-flag-random' },
  { bit: 0x0008, label: 'Only the player can start the child replies', short: 'Player starts', help: 'dialogue-flag-player-only' },
  { bit: 0x0020, label: 'Random end', short: 'Random end', help: 'dialogue-flag-random-end' },
  { bit: 0x0100, label: "Child replies don't reuse this reply's reset time", short: 'Keeps reset', help: 'dialogue-flag-reset' },
  { bit: 0x0200, label: 'Every child reply is random', short: 'All random', help: 'dialogue-flag-force-random' },
  { bit: 0x0800, label: "Don't finish all replies before repeating", short: 'Repeats', help: 'dialogue-flag-repeat' },
] as const;

const CP1252_HIGH = new Set([
  0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d,
  0x8f, 0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d,
  0x17e, 0x178,
]);

export function textProblem(text: string): string | null {
  for (const ch of text) {
    const code = ch.codePointAt(0) ?? 0;
    if (code < 0x80 || (code >= 0xa0 && code <= 0xff) || CP1252_HIGH.has(code)) continue;
    const hex = code.toString(16).toUpperCase().padStart(4, '0');
    return `The character "${ch}" (U+${hex}) cannot be stored in game text. Replace it with a standard letter or punctuation mark.`;
  }
  return null;
}

export function parseDialogue(raw: string | object): DialogueData {
  const value: unknown = typeof raw === 'string' ? JSON.parse(raw) : raw;
  const data = value as Partial<DialogueData> | null;
  if (!data || !Array.isArray(data.branches) || !Array.isArray(data.topics)) {
    throw new Error('GetDialogue returned an unexpected shape.');
  }
  return data as DialogueData;
}

export const topicTitle = (topic: DialogueTopic): string => topic.name || topic.editorId || topic.formKey;

export const stringTableRef = (id: number): string => `string table #${id}`;

export const topicLine = (topic: DialogueTopic): string =>
  topic.name || (topic.nameId !== undefined ? stringTableRef(topic.nameId) : 'No line text yet.');

export const lineText = (response: DialogueResponse): string =>
  response.text ?? (response.textId !== undefined ? stringTableRef(response.textId) : '');

export const usesStringTable = (response: DialogueResponse): boolean =>
  response.text === undefined && response.textId !== undefined;

export const emotionLabel = (response: DialogueResponse, labels: Record<string, string>): string =>
  response.emotion ? (labels[response.emotion] ?? response.emotion) : 'No emotion';

export const isLocalized = (info: DialogueInfo): boolean => info.responses.some(r => r.textId !== undefined);

export function responseSpec(response: DialogueResponse): Record<string, unknown> {
  const spec: Record<string, unknown> = {
    number: response.number,
    interruptPercent: response.interruptPercent,
    cameraTargetAlias: response.cameraTargetAlias,
    cameraLocationAlias: response.cameraLocationAlias,
  };
  if (response.text !== undefined) spec.text = response.text;
  if (response.scriptNotes !== undefined) spec.scriptNotes = response.scriptNotes;
  if (response.emotion) spec.emotion = response.emotion;
  if (response.sound) spec.sound = response.sound;
  return spec;
}

export interface Created {
  ok: boolean;
  formKey: string | null;
}

export interface FragmentCode {
  end: boolean;
  scriptName: string;
  outputDir: string;
  importsDir: string;
  code: string;
  kmyQuest: string;
}

export interface DialogueActions {
  createBranch(editorId: string): Promise<Created>;
  createTopic(topic: NewTopic): Promise<Created>;
  setBranchStart(branch: DialogueBranch, topic: DialogueTopic): Promise<boolean>;
  addReply(topic: DialogueTopic, text: string): Promise<boolean>;
  saveLine(info: DialogueInfo, index: number, change: LineChange): Promise<boolean>;
  setFlags(info: DialogueInfo, flags: number): Promise<boolean>;
  removeReply(info: DialogueInfo): Promise<boolean>;
  setFragmentCode(info: DialogueInfo, fragment: FragmentCode): Promise<boolean>;
}

export type Write = (call: () => Promise<unknown>) => Promise<boolean>;

const lineAfter = (response: DialogueResponse, change: LineChange): DialogueResponse => ({
  ...response,
  text: change.text ?? response.text,
  number: change.number ?? response.number,
  emotion: change.emotion === undefined ? response.emotion : change.emotion,
});

export function createdFormKey(made: unknown): string | null {
  if (typeof made === 'string') {
    try {
      return createdFormKey(JSON.parse(made) as unknown);
    } catch {
      return made === '' ? null : made;
    }
  }
  const key = (made as { formKey?: unknown } | null)?.formKey;
  return typeof key === 'string' ? key : null;
}

export function buildActions(b: Backend, plugin: string, quest: string, write: Write,
  push: (entry: UndoEntry) => void): DialogueActions {
  const setInfo = (info: DialogueInfo, spec: Record<string, unknown>) =>
    write(() => b.SetInfo(plugin, info.formKey, spec));

  const create = async (call: () => Promise<unknown>): Promise<Created> => {
    const made: { formKey: string | null } = { formKey: null };
    const ok = await write(async () => { made.formKey = createdFormKey(await call()); });
    return { ok, formKey: made.formKey };
  };

  const editInfo = async (info: DialogueInfo, change: Record<string, unknown>, before: Record<string, unknown>,
    label: string): Promise<boolean> => {
    const ok = await setInfo(info, change);
    if (ok) push({ label, undo: () => void setInfo(info, before), redo: () => void setInfo(info, change) });
    return ok;
  };

  return {
    createBranch: editorId => create(() => b.CreateDialogueBranch(plugin, quest, { editorId })),

    createTopic: topic => {
      const spec: Record<string, unknown> = { editorId: topic.editorId, name: topic.name, priority: topic.priority };
      if (topic.branch) spec.branch = topic.branch;
      return create(() => b.CreateDialogueTopic(plugin, quest, spec));
    },

    async setBranchStart(branch, topic) {
      const previous = branch.topic;
      const ok = await write(() => b.SetDialogueBranchStart(plugin, branch.formKey, topic.formKey));
      if (ok && previous) {
        push({
          label: 'Change start topic',
          undo: () => void write(() => b.SetDialogueBranchStart(plugin, branch.formKey, previous)),
          redo: () => void write(() => b.SetDialogueBranchStart(plugin, branch.formKey, topic.formKey)),
        });
      }
      return ok;
    },

    addReply: (topic, text) => write(() => b.CreateInfo(plugin, topic.formKey, { responses: [{ text }] })),

    saveLine: (info, index, change) => editInfo(info,
      { responses: info.responses.map((r, i) => responseSpec(i === index ? lineAfter(r, change) : r)) },
      { responses: info.responses.map(r => responseSpec(r)) },
      'Change line'),

    setFlags: (info, flags) => editInfo(info, { flags }, { flags: info.flags }, 'Change reply flags'),

    removeReply: info => write(() => b.RemoveInfo(plugin, info.formKey)),

    setFragmentCode: (info, fragment) => write(() => b.SetInfoFragmentCode(plugin, info.formKey, fragment.end ? 1 : 0,
      fragment.scriptName.trim(), fragment.outputDir.trim(), fragment.importsDir.trim(), fragment.code,
      fragment.kmyQuest.trim())),
  };
}

export function useDialogueActions(b: Backend | undefined, plugin: string | undefined, quest: string | undefined,
  write: Write, push: (entry: UndoEntry) => void): DialogueActions | null {
  return useMemo(() => b && plugin && quest ? buildActions(b, plugin, quest, write, push) : null,
    [b, plugin, quest, write, push]);
}
