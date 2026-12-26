import { useCallback, useEffect, useState } from 'react';

const VISIBLE_KEY = 'assistant.visible';
const USE_AI_KEY = 'assistant.useAi';
const CHANGED_EVENT = 'fo4:assistant-prefs';

export interface AssistantPrefs {
  visible: boolean;
  useAi: boolean;
}

function readFlag(key: string): boolean {
  try { return localStorage.getItem(key) !== '0'; } catch { return true; }
}

export function readAssistantPrefs(): AssistantPrefs {
  return { visible: readFlag(VISIBLE_KEY), useAi: readFlag(USE_AI_KEY) };
}

export function writeAssistantPrefs(patch: Partial<AssistantPrefs>): void {
  try {
    if (patch.visible !== undefined) localStorage.setItem(VISIBLE_KEY, patch.visible ? '1' : '0');
    if (patch.useAi !== undefined) localStorage.setItem(USE_AI_KEY, patch.useAi ? '1' : '0');
  } catch { return; }
  window.dispatchEvent(new Event(CHANGED_EVENT));
}

export function useAssistantPrefs(): [AssistantPrefs, (patch: Partial<AssistantPrefs>) => void] {
  const [prefs, setPrefs] = useState(readAssistantPrefs);
  useEffect(() => {
    const sync = () => setPrefs(readAssistantPrefs());
    window.addEventListener(CHANGED_EVENT, sync);
    return () => window.removeEventListener(CHANGED_EVENT, sync);
  }, []);
  const update = useCallback((patch: Partial<AssistantPrefs>) => writeAssistantPrefs(patch), []);
  return [prefs, update];
}
