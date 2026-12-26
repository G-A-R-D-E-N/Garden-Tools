import { useState } from 'react';
import type { LineRef } from './dialogueModel';

export type DialogueTab = 'conversation' | 'topics' | 'details' | 'scripts' | 'export';

export function useDialogueView() {
  const [topicKey, setTopicKey] = useState<string | null>(null);
  const [line, setLine] = useState<LineRef | null>(null);
  const [tab, setTab] = useState<DialogueTab>('topics');

  const openTab = (next: DialogueTab) => {
    setTab(next);
    document.getElementById(`dlg-tab-${next}`)?.focus();
  };

  const clear = () => {
    setTopicKey(null);
    setLine(null);
    setTab('topics');
  };

  return { topicKey, setTopicKey, line, setLine, tab, setTab, openTab, clear };
}
