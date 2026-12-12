import { useSyncExternalStore } from 'react';
import type { TargetRequest } from './PluginTargetDialog';

export const ACTIVE_FILE_KEY = 'fo4ide.activeFile';

interface LoadedPlugin { Name: string; Editable: boolean }

const listeners = new Set<() => void>();

const sameName = (a: string, b: string): boolean => a.toLowerCase() === b.toLowerCase();

export function getActiveFile(): string | null {
  try {
    return localStorage.getItem(ACTIVE_FILE_KEY) || null;
  } catch {
    return null;
  }
}

export function setActiveFile(name: string | null): void {
  try {
    if (name) localStorage.setItem(ACTIVE_FILE_KEY, name);
    else localStorage.removeItem(ACTIVE_FILE_KEY);
  } catch {
    return;
  }
  for (const listener of [...listeners]) listener();
}

export function subscribeActiveFile(listener: () => void): () => void {
  listeners.add(listener);
  return () => { listeners.delete(listener); };
}

export function useActiveFile(): string | null {
  return useSyncExternalStore(subscribeActiveFile, getActiveFile, () => null);
}

// Requires: an empty list means the load order is not known yet, so it never clears the active file.
export function pruneActiveFile(plugins: readonly LoadedPlugin[]): void {
  const current = getActiveFile();
  if (!current || plugins.length === 0) return;
  if (!plugins.some(p => p.Editable && sameName(p.Name, current))) setActiveFile(null);
}

export function withActiveFile(request: TargetRequest): TargetRequest {
  const active = getActiveFile();
  return active ? { ...request, defaultTarget: active } : request;
}

export function isNewPlugin(plugins: readonly LoadedPlugin[], name: string): boolean {
  return !plugins.some(p => sameName(p.Name, name));
}
