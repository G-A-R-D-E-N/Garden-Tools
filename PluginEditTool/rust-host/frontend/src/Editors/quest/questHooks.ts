import { useEffect, useRef, useState } from 'react';
import { type Backend, getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import { onRustHost } from '../../core/unportedMethods';
import { friendlyError, type FriendlyMessage } from '../friendlyErrors';
import type { UndoEntry } from '../useUndoStack';
import type { HelpTopic } from '../help/helpTopic';
import {
  CHECK_LIMIT,
  localFindings,
  nativeFindings,
  parseCheckRows,
  readFragments,
  readQuest,
  readQuestScope,
  sortFindings,
  writeAliases,
  writeObjectives,
  writeStages,
  type CheckFinding,
  type FragmentRead,
  type QuestAlias,
  type QuestObjective,
  type QuestSnapshot,
  type QuestStage,
  type StageEdit,
} from './questModel';

function enqueue<T>(queue: { current: (() => Promise<unknown>)[] }, job: () => Promise<T>): Promise<T> {
  return new Promise<T>((resolve, reject) => {
    queue.current.push(() => job().then(resolve, reject));
    if (queue.current.length !== 1) return;
    const drain = () => {
      const next = queue.current[0];
      if (next) void next().finally(() => { queue.current.shift(); drain(); });
    };
    drain();
  });
}

const rowCount = (rows: unknown[]): number =>
  rows.reduce<number>((n, row) => n + 1 + ((row as { targets?: unknown[] }).targets?.length ?? 0), 0);

export function useQuestRecord(plugin: string, formKey: string, push: (entry: UndoEntry) => void, reset: () => void) {
  const backend = getBackend();
  const [snapshot, setSnapshot] = useState<QuestSnapshot | null>(null);
  const [error, setError] = useState<FriendlyMessage | null>(() => (backend ? null : { text: 'No backend bridge.' }));
  const latestStages = useRef<QuestStage[]>([]);
  const latestObjectives = useRef<QuestObjective[]>([]);
  const latestAliases = useRef<QuestAlias[]>([]);
  const stageQueue = useRef<(() => Promise<unknown>)[]>([]);
  const objectiveQueue = useRef<(() => Promise<unknown>)[]>([]);
  const aliasQueue = useRef<(() => Promise<unknown>)[]>([]);
  const fragmentRequest = useRef(0);

  useEffect(() => {
    if (!backend) return;
    let live = true;
    readQuest(backend, plugin, formKey).then(
      loaded => {
        if (!live) return;
        latestStages.current = loaded.stages;
        latestObjectives.current = loaded.objectives;
        latestAliases.current = loaded.aliases;
        setSnapshot(loaded);
      },
      (e: unknown) => { if (live) setError(friendlyError(errorText(e))); });
    return () => { live = false; };
  }, [backend, plugin, formKey]);

  const storeField = <K extends keyof QuestSnapshot>(key: K) => (value: QuestSnapshot[K]) =>
    setSnapshot(s => (s ? { ...s, [key]: value } : s));

  const commitList = <T,>(edit: (current: T[]) => T[], label: string, latest: { current: T[] },
    queue: { current: (() => Promise<unknown>)[] }, write: (value: T[]) => Promise<unknown>, store: (value: T[]) => void) => {
    const apply = (change: (current: T[]) => T[], record: boolean): Promise<void> => {
      setError(null);
      return enqueue(queue, async () => {
        const prev = latest.current;
        const next = change(prev);
        if (next === prev) return;
        try {
          await write(next);
          latest.current = next;
          store(next);
          if (!record) return;
          // The Rust host cannot rebuild a removed stage or target, so no undo snapshot may need one.
          if (onRustHost() && rowCount(next) < rowCount(prev)) reset();
          else push({ label, undo: () => apply(() => prev, false), redo: () => apply(() => next, false) });
        } catch (e) {
          setError(friendlyError(errorText(e)));
          if (!record) throw e;
        }
      });
    };
    void apply(edit, true);
  };

  const editStages = (edit: StageEdit, label: string) => {
    if (!backend || !snapshot) return;
    commitList(edit, label, latestStages, stageQueue, value => writeStages(backend, plugin, formKey, value), storeField('stages'));
  };

  const commitObjectives = (edit: (current: QuestObjective[]) => QuestObjective[], label: string) => {
    if (!backend || !snapshot) return;
    commitList(edit, label, latestObjectives, objectiveQueue, value => writeObjectives(backend, plugin, formKey, value), storeField('objectives'));
  };

  const commitAliases = (edit: (current: QuestAlias[]) => QuestAlias[], label: string) => {
    if (!backend || !snapshot) return;
    commitList(edit, label, latestAliases, aliasQueue, value => writeAliases(backend, plugin, formKey, value), storeField('aliases'));
  };

  const refreshFragments = (importsDir: string) => {
    if (!backend) return;
    const request = ++fragmentRequest.current;
    readFragments(backend, plugin, formKey, importsDir).then((fragments: FragmentRead) => {
      if (request !== fragmentRequest.current) return;
      storeField('jumps')(fragments.jumps);
      storeField('fragmentScripts')(fragments.scripts);
    }, () => {
      if (request === fragmentRequest.current) storeField('fragmentScripts')(null);
    });
  };

  return { snapshot, error, editStages, commitObjectives, commitAliases, refreshFragments };
}

export const BACKEND_TIMEOUT_MS = 60_000;
export const TIMEOUT_TEXT = 'The check did not finish. The backend did not answer.';
const FAILED_TEXT = 'Checking this quest failed.';

class BackendTimeout extends Error {}

export interface CheckResult {
  findings: CheckFinding[];
  checkedAt: Date;
  snapshot: QuestSnapshot;
  backendDone: boolean;
}

async function remoteFindings(b: Backend, plugin: string, formKey: string): Promise<CheckFinding[]> {
  const [raw, scope] = await Promise.all([b.CheckQuest(plugin, formKey, CHECK_LIMIT), readQuestScope(b, plugin, formKey)]);
  return nativeFindings(parseCheckRows(raw), scope);
}

export function useQuestCheck(plugin: string, formKey: string, snapshot: QuestSnapshot | null) {
  const backend = getBackend();
  const [result, setResult] = useState<CheckResult | null>(null);
  const [running, setRunning] = useState(false);
  const [error, setError] = useState<FriendlyMessage | null>(null);
  const request = useRef(0);
  const timer = useRef<ReturnType<typeof setTimeout> | undefined>(undefined);

  useEffect(() => () => {
    ++request.current;
    clearTimeout(timer.current);
  }, []);

  const run = () => {
    if (!backend || !snapshot) return;
    const id = ++request.current;
    const checked = snapshot;
    const local = localFindings(checked);
    clearTimeout(timer.current);
    setRunning(true);
    setError(null);
    setResult({ findings: sortFindings(local), checkedAt: new Date(), snapshot: checked, backendDone: false });
    const deadline = new Promise<never>((_, reject) => {
      timer.current = setTimeout(() => reject(new BackendTimeout()), BACKEND_TIMEOUT_MS);
    });
    Promise.race([remoteFindings(backend, plugin, formKey), deadline]).then(remote => {
      if (id !== request.current) return;
      clearTimeout(timer.current);
      setResult({ findings: sortFindings([...local, ...remote]), checkedAt: new Date(), snapshot: checked, backendDone: true });
      setRunning(false);
    }, (e: unknown) => {
      if (id !== request.current) return;
      clearTimeout(timer.current);
      setResult({ findings: sortFindings(local), checkedAt: new Date(), snapshot: checked, backendDone: false });
      setError(e instanceof BackendTimeout ? { text: TIMEOUT_TEXT } : { text: FAILED_TEXT, details: errorText(e) });
      setRunning(false);
    });
  };

  return { run, result, running, error, outOfDate: result !== null && result.snapshot !== snapshot };
}

export const QUEST_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'quest-stage-flags',
    title: 'Stage options',
    body: 'Run when the stage starts runs the stage\'s scripts as soon as the quest reaches it. Run when the stage stops does the same when the quest leaves it. Keep instance data from here on keeps the data that scripts store for this quest. If you are not sure, leave them off.',
    related: ['quest-stage'],
  },
  {
    id: 'quest-stage-log',
    title: 'Log entry',
    body: 'A log entry is the journal line the player reads when the quest reaches this stage. Write it as a short sentence, such as "Find the courier at the docks". Leave it empty if the stage should not show anything. Saving the stages rewrites every log entry. You can add or delete log entries. Conditions stay with their log entry when you save, and deleting an entry deletes its conditions. Conditions opens the list of conditions for that log entry, where you can add, change or remove them.',
    related: ['quest-stage'],
  },
  {
    id: 'quest-stage-entry-flags',
    title: 'Log entry outcome',
    body: 'Completes the quest marks the quest as finished when this log entry is reached. Fails the quest marks it as failed. Leave both off for a normal step.',
    related: ['quest-stage-log'],
  },
  {
    id: 'quest-objective-index',
    title: 'Objective number',
    body: 'Every objective needs its own number. Scripts use this number to show, complete or track the objective, so two objectives in one quest can never share it.',
    related: ['objective'],
  },
  {
    id: 'quest-objective-text',
    title: 'Objective text',
    body: 'This is the goal the player sees in the quest list, such as "Find the courier". Keep it short and say what to do next.',
    related: ['objective'],
  },
  {
    id: 'quest-objective-flags',
    title: 'Objective options',
    body: 'Shown together with the previous objective makes this objective count as part of the one before it, so both show as one goal. Do not count in the player statistics keeps this goal out of the game\'s statistics.',
    related: ['objective'],
  },
  {
    id: 'quest-objective-targets',
    title: 'Objective targets',
    body: 'A target is an alias that this objective points at. The game uses it to show where the player should go or who to talk to. Add an alias on the Aliases pane first.',
    related: ['objective', 'alias'],
  },
  {
    id: 'quest-alias-kind',
    title: 'Alias kind',
    body: 'Reference is one specific actor or object, such as a named NPC. Location is a place, such as a town or a building. Collection is a group of references that the game fills in order.',
    related: ['alias'],
  },
  {
    id: 'quest-alias-name',
    title: 'Alias name',
    body: 'The name scripts and the Creation Kit use to refer to this alias. Use a clear name such as "Courier" so you can find it later.',
    related: ['alias'],
  },
  {
    id: 'quest-alias-flags',
    title: 'Alias flags',
    body: 'A number that stores this alias\'s options. The editor keeps the number as it is. The names of the individual options are not shown yet, so change this only if you know the value you need.',
    related: ['alias'],
  },
  {
    id: 'quest-alias-fill',
    title: 'Fill rule',
    body: 'A fill rule tells the game which actor, object or place to put in an alias when the quest starts. This editor cannot show or edit fill rules, keywords or items. Saving keeps them as they are. Conditions on a reference or location alias can be edited with its Conditions button.',
    related: ['alias'],
  },
  {
    id: 'quest-fragment',
    title: 'Script fragment',
    body: 'A fragment is a short script function that runs when the quest reaches a log entry. This editor writes the function to a .psc source file and a .pex compiled file, in the output folder you choose.',
    related: ['quest-stage'],
  },
  {
    id: 'quest-fragment-action',
    title: 'Fragment action',
    body: 'Show objective number shows the objective with that number. Complete objective number marks it as done. Set quest to stage moves the quest to that stage number. Run Papyrus code adds your own statements to the function; it is checked and compiled before anything is written. Fill in the kmyQuest type with your quest script\'s name to use kmyQuest in that code, as the Creation Kit does. Each action runs in the order listed.',
    related: ['objective', 'quest-stage'],
  },
  {
    id: 'quest-fragment-output',
    title: 'Script folders',
    body: 'The output folder receives the .psc and .pex files for this script. The imports folder is where the script looks for game scripts it uses, usually the game\'s Data\\Scripts\\Source\\User folder.',
    related: ['quest-fragment'],
  },
  {
    id: 'quest-check',
    title: 'Check this quest',
    body: 'Check this quest looks for problems that stop this quest from working. It checks that a stage completes or fails the quest, that each stage has journal text or an objective with its number, that each objective has a stage with its number and points only at aliases that exist, that no two stages share a number, that script jumps go to stages that exist, and that fragment scripts compile. It also lists the game record checker results for this quest, its dialogue and its scenes. Errors are listed before warnings, and info lines mean something could not be read so it was not checked. The list is out of date after you save a stage, objective, alias or fragment, so check again. If the record checker hits its row limit, a warning says the list may be missing problems.',
    related: ['quest-stage', 'quest-fragment'],
  },
];
