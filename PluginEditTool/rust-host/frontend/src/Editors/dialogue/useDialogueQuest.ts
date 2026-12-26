import { useRef, useState } from 'react';
import type { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import { friendlyError, type FriendlyMessage } from '../friendlyErrors';
import type { UndoEntry } from '../useUndoStack';
import { parseDialogue, CONDITIONS_PATH, type DialogueData, type DialogueInfo } from './dialogueModel';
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

export function useReplyConditions(
  backend: Backend,
  { quest, fail, refresh, write }: ReturnType<typeof useDialogueQuest>,
  push: (entry: UndoEntry) => void,
) {
  const [conditionsFor, setConditionsFor] = useState<{ info: DialogueInfo; before: string } | null>(null);

  const openConditions = async (info: DialogueInfo) => {
    if (!backend || !quest) return;
    try {
      const before = await backend.GetConditionsAt(quest.plugin, info.formKey, CONDITIONS_PATH);
      setConditionsFor({ info, before });
    } catch (e) {
      fail(e);
    }
  };

  const conditionsSaved = async () => {
    if (!backend || !quest || !conditionsFor) return;
    const { info, before } = conditionsFor;
    const plugin = quest.plugin;
    setConditionsFor(null);
    const restore = (raw: string) => () => {
      void write(() => backend.SetConditionsAt(plugin, info.formKey, CONDITIONS_PATH, raw));
    };
    try {
      const after = await backend.GetConditionsAt(plugin, info.formKey, CONDITIONS_PATH);
      if (after !== before) push({ label: 'Change reply conditions', undo: restore(before), redo: restore(after) });
    } catch (e) {
      fail(e);
    }
    await refresh(quest);
  };

  return { conditionsFor, setConditionsFor, openConditions, conditionsSaved };
}
