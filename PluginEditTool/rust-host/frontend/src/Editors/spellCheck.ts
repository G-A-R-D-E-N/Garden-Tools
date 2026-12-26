import { useSyncExternalStore } from 'react';

export const SPELL_CHECK_KEY = 'fo4ide.editors.spellCheck';

const listeners = new Set<() => void>();
let enabled: boolean | null = null;

function stored(): boolean {
  try {
    return window.localStorage.getItem(SPELL_CHECK_KEY) !== 'off';
  } catch {
    return true;
  }
}

function persist(on: boolean): boolean {
  try {
    window.localStorage.setItem(SPELL_CHECK_KEY, on ? 'on' : 'off');
    return true;
  } catch {
    return false;
  }
}

export const spellCheckEnabled = (): boolean => (enabled ??= stored());

export function setSpellCheckEnabled(on: boolean): void {
  enabled = on;
  persist(on);
  for (const listener of listeners) listener();
}

function subscribe(listener: () => void): () => void {
  listeners.add(listener);
  return () => { listeners.delete(listener); };
}

export function useSpellCheck(): boolean {
  return useSyncExternalStore(subscribe, spellCheckEnabled, () => true);
}
