import { useEffect, useRef, useSyncExternalStore } from 'react';

const HIDDEN_CHANGED = 'pet:record-hidden-plugins';
const RECORD_JUMP = 'pet:record-jump';

let hidden: { formKey: string; plugins: string[] } = { formKey: '', plugins: [] };
const NONE: string[] = [];

const subscribe = (fn: () => void) => {
  window.addEventListener(HIDDEN_CHANGED, fn);
  return () => window.removeEventListener(HIDDEN_CHANGED, fn);
};

export function useHiddenPlugins(formKey: string): string[] {
  const snap = useSyncExternalStore(subscribe, () => hidden);
  return snap.formKey === formKey ? snap.plugins : NONE;
}

export function toggleHiddenPlugin(formKey: string, plugin: string) {
  const cur = hidden.formKey === formKey ? hidden.plugins : [];
  hidden = { formKey, plugins: cur.includes(plugin) ? cur.filter(p => p !== plugin) : [...cur, plugin] };
  window.dispatchEvent(new Event(HIDDEN_CHANGED));
}

export const jumpToRecordTarget = (target: string) =>
  window.dispatchEvent(new CustomEvent<string>(RECORD_JUMP, { detail: target }));

export function useRecordJump(onJump: (target: string) => void) {
  const latest = useRef(onJump);
  useEffect(() => { latest.current = onJump; });
  useEffect(() => {
    const fn = (e: Event) => latest.current((e as CustomEvent<string>).detail);
    window.addEventListener(RECORD_JUMP, fn);
    return () => window.removeEventListener(RECORD_JUMP, fn);
  }, []);
}
