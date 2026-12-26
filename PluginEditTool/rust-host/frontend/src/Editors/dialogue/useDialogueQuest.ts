import { useEffect, useRef, useState } from 'react';
import type { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import { friendlyError, type FriendlyMessage } from '../friendlyErrors';
import type { UndoEntry } from '../useUndoStack';
import { ensureWritten, parseDialogue, CONDITIONS_PATH, type DialogueData, type DialogueInfo } from './dialogueModel';
import type { PickedRecord } from './DialogueOverlays';

type Backend = ReturnType<typeof getBackend>;

export function useDialogueQuest(backend: Backend) {
  const [quest, setQuest] = useState<PickedRecord | null>(null);
  const activeQuest = useRef<PickedRecord | null>(null);
  const request = useRef(0);
  const [loadedQuest, setLoadedQuest] = useState<PickedRecord | null>(null);
  const [dialogue, setDialogue] = useState<DialogueData | null>(null);
  const [loading, setLoading] = useState(false);
  const [labels, setLabels] = useState<Record<string, string>>({});
  const [error, setError] = useState<FriendlyMessage | null>(null);

  const fail = (e: unknown) => setError(friendlyError(errorText(e)));

  const refresh = async (picked: PickedRecord) => {
    if (!backend || activeQuest.current !== picked) return;
    const generation = ++request.current;
    try {
      const data = parseDialogue(await backend.GetDialogue(picked.plugin, picked.formKey));
      if (activeQuest.current !== picked || request.current !== generation) return;
      setDialogue(data);
      setLoadedQuest(picked);
      const emotions = [...new Set(data.topics.flatMap(t => t.infos.flatMap(i =>
        i.responses.flatMap(r => (r.emotion ? [r.emotion] : [])))))];
      if (emotions.length > 0) {
        const got: Record<string, string> = JSON.parse(await backend.ResolveFormKeyLabels(emotions.join(',')));
        if (activeQuest.current === picked && request.current === generation) setLabels(prev => ({ ...prev, ...got }));
      }
    } catch (e) {
      if (activeQuest.current === picked && request.current === generation) fail(e);
    }
  };

  const write = async (call: () => Promise<unknown>): Promise<boolean> => {
    if (!quest || activeQuest.current !== quest || loadedQuest !== quest) return false;
    setError(null);
    try {
      await call();
    } catch (e) {
      if (activeQuest.current === quest) fail(e);
      return false;
    }
    if (activeQuest.current !== quest) return false;
    if (quest) await refresh(quest);
    return activeQuest.current === quest;
  };

  const load = async (picked: PickedRecord) => {
    activeQuest.current = picked;
    request.current++;
    setError(null);
    setQuest(picked);
    setDialogue(null);
    setLoadedQuest(null);
    setLoading(true);
    await refresh(picked);
    if (activeQuest.current === picked) setLoading(false);
  };

  return { quest, loadedQuest, dialogue, loading, labels, error, fail, refresh, write, load };
}

export interface ConditionsSession {
  sessionId: number;
  info: DialogueInfo;
  before: string;
}

export function useReplyConditions(
  backend: Backend,
  { quest, fail, refresh, write }: ReturnType<typeof useDialogueQuest>,
  push: (entry: UndoEntry) => void,
) {
  const [conditionsFor, setConditionsFor] = useState<ConditionsSession | null>(null);
  const conditionsRef = useRef<ConditionsSession | null>(null);
  const questRef = useRef(quest);
  const questGenRef = useRef(0);
  const openRequestRef = useRef(0);
  const sessionSeqRef = useRef(0);

  useEffect(() => {
    conditionsRef.current = conditionsFor;
  }, [conditionsFor]);

  useEffect(() => {
    if (questRef.current !== quest) {
      questRef.current = quest;
      questGenRef.current++;
      openRequestRef.current++;
      conditionsRef.current = null;
      setConditionsFor(null);
    }
  }, [quest]);

  useEffect(() => () => {
    questGenRef.current++;
    openRequestRef.current++;
  }, []);

  const closeConditions = (sessionId?: number) => {
    if (sessionId !== undefined && conditionsRef.current?.sessionId !== sessionId) return;
    openRequestRef.current++;
    conditionsRef.current = null;
    setConditionsFor(null);
  };

  const openConditions = async (info: DialogueInfo) => {
    if (!backend || !quest) return;
    const targetQuest = quest;
    const questGen = questGenRef.current;
    const requestId = ++openRequestRef.current;
    try {
      const before = await backend.GetConditionsAt(targetQuest.plugin, info.formKey, CONDITIONS_PATH);
      if (openRequestRef.current !== requestId || questGenRef.current !== questGen || questRef.current !== targetQuest) {
        return;
      }
      const next: ConditionsSession = { sessionId: ++sessionSeqRef.current, info, before };
      conditionsRef.current = next;
      setConditionsFor(next);
    } catch (e) {
      if (openRequestRef.current === requestId && questGenRef.current === questGen && questRef.current === targetQuest) {
        fail(e);
      }
    }
  };

  const conditionsSaved = async (sessionId?: number) => {
    const active = conditionsRef.current;
    if (!backend || !quest || !active) return;
    if (sessionId !== undefined && active.sessionId !== sessionId) return;
    const targetQuest = quest;
    const questGen = questGenRef.current;
    const { info, before } = active;
    const plugin = targetQuest.plugin;
    conditionsRef.current = null;
    setConditionsFor(null);
    const restore = (raw: string) => () =>
      ensureWritten(write(() => backend.SetConditionsAt(plugin, info.formKey, CONDITIONS_PATH, raw)));
    try {
      const after = await backend.GetConditionsAt(plugin, info.formKey, CONDITIONS_PATH);
      if (questGenRef.current !== questGen || questRef.current !== targetQuest) return;
      if (after !== before) push({ label: 'Change reply conditions', undo: restore(before), redo: restore(after) });
    } catch (e) {
      if (questGenRef.current === questGen && questRef.current === targetQuest) fail(e);
      return;
    }
    if (questGenRef.current === questGen && questRef.current === targetQuest) {
      await refresh(targetQuest);
    }
  };

  return { conditionsFor, closeConditions, openConditions, conditionsSaved };
}
