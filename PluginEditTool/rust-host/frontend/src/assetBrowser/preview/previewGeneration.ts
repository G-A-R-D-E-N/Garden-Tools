import { useSyncExternalStore } from 'react';

let generation = 0;
const listeners = new Set<() => void>();

const subscribe = (listener: () => void) => {
  listeners.add(listener);
  return () => { listeners.delete(listener); };
};

export function bumpPreviewGeneration(): void {
  generation += 1;
  for (const listener of listeners) listener();
}

export const usePreviewGeneration = (): number => useSyncExternalStore(subscribe, () => generation);
