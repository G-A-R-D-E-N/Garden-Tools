import { useSyncExternalStore } from 'react';

export type ModChangeCategory =
  | 'plugin'
  | 'cell'
  | 'script'
  | 'animation'
  | 'mesh'
  | 'material'
  | 'texture'
  | 'audio'
  | 'other';

export interface ModChangeEntry {
  id: string;
  category: ModChangeCategory;
  label: string;
  detail: string;
  sourcePath: string;
  relativePath: string;
  pluginName?: string;
  needsSave?: boolean;
  needsCompile?: boolean;
  included: boolean;
  updatedAt: number;
}

export interface RecordModChangeInput {
  id?: string;
  category?: ModChangeCategory;
  label: string;
  detail?: string;
  sourcePath?: string;
  relativePath?: string;
  pluginName?: string;
  needsSave?: boolean;
  needsCompile?: boolean;
}

const STORAGE_KEY = 'fo4ide.modChangeLedger.v1';
const DATA_ROOT_FOLDERS = [
  'meshes',
  'textures',
  'materials',
  'scripts',
  'sound',
  'music',
  'interface',
  'strings',
  'vis',
  'lodsettings',
  'misc',
  'seq',
  'f4se',
  'mcm',
];

export function inferRelativeDataPath(filePath: string): string {
  const normalized = filePath.replace(/\//g, '\\').trim();
  if (!normalized) return '';
  const lower = normalized.toLowerCase();

  const dataIdx = lower.lastIndexOf('\\data\\');
  if (dataIdx !== -1) {
    return normalized.slice(dataIdx + 6);
  }

  for (const folder of DATA_ROOT_FOLDERS) {
    const marker = `\\${folder}\\`;
    const idx = lower.lastIndexOf(marker);
    if (idx !== -1) {
      return normalized.slice(idx + 1);
    }
    if (lower.startsWith(`${folder}\\`)) {
      return normalized;
    }
  }

  const slash = normalized.lastIndexOf('\\');
  return slash >= 0 ? normalized.slice(slash + 1) : normalized;
}

export function inferChangeCategory(filePath: string): ModChangeCategory {
  const lower = filePath.toLowerCase();
  if (lower.endsWith('.esp') || lower.endsWith('.esm') || lower.endsWith('.esl')) return 'plugin';
  if (lower.endsWith('.psc') || lower.endsWith('.pex')) return 'script';
  if (lower.endsWith('.hkx')) return 'animation';
  if (lower.endsWith('.nif') || lower.endsWith('.bto') || lower.endsWith('.btr')) return 'mesh';
  if (lower.endsWith('.bgsm') || lower.endsWith('.bgem')) return 'material';
  if (lower.endsWith('.dds')) return 'texture';
  if (lower.endsWith('.wav') || lower.endsWith('.xwm') || lower.endsWith('.fuz') || lower.endsWith('.lip')) return 'audio';
  return 'other';
}

let entries: ModChangeEntry[] = loadStored();
const listeners = new Set<() => void>();

function loadStored(): ModChangeEntry[] {
  try {
    const raw = localStorage.getItem(STORAGE_KEY);
    if (!raw) return [];
    const parsed = JSON.parse(raw);
    return Array.isArray(parsed) ? (parsed as ModChangeEntry[]) : [];
  } catch {
    return [];
  }
}

function persistAndNotify() {
  try {
    localStorage.setItem(STORAGE_KEY, JSON.stringify(entries));
  } catch {
    void 0;
  }
  for (const fn of listeners) fn();
}

export function getModChanges(): ModChangeEntry[] {
  return entries;
}

export function subscribeModChanges(listener: () => void): () => void {
  listeners.add(listener);
  return () => { listeners.delete(listener); };
}

export function useModChanges(): ModChangeEntry[] {
  return useSyncExternalStore(subscribeModChanges, getModChanges, getModChanges);
}

function changeId(input: RecordModChangeInput, category: ModChangeEntry['category'], sourcePath: string): string {
  if (input.id != null) return input.id;
  if (input.pluginName && category === 'plugin') return `plugin:${input.pluginName.toLowerCase()}`;
  return sourcePath ? `file:${sourcePath.toLowerCase()}` : `${category}:${input.label.toLowerCase()}`;
}

export function recordModChange(input: RecordModChangeInput): ModChangeEntry {
  const sourcePath = (input.sourcePath ?? '').trim();
  const relativePath = (input.relativePath ?? (sourcePath ? inferRelativeDataPath(sourcePath) : '')).trim();
  const category = input.category ?? inferChangeCategory(sourcePath || relativePath || input.pluginName || '');
  const id = changeId(input, category, sourcePath);

  const existing = entries.find(e => e.id === id);
  const next: ModChangeEntry = {
    id,
    category,
    label: input.label,
    detail: input.detail ?? existing?.detail ?? '',
    sourcePath: sourcePath || existing?.sourcePath || '',
    relativePath: relativePath || existing?.relativePath || '',
    pluginName: input.pluginName ?? existing?.pluginName,
    needsSave: input.needsSave ?? existing?.needsSave ?? false,
    needsCompile: input.needsCompile ?? existing?.needsCompile ?? sourcePath.toLowerCase().endsWith('.psc'),
    included: existing ? existing.included : true,
    updatedAt: Date.now(),
  };

  entries = [next, ...entries.filter(e => e.id !== id)];
  persistAndNotify();
  return next;
}

export function setModChangeIncluded(id: string, included: boolean): void {
  entries = entries.map(e => (e.id === id ? { ...e, included } : e));
  persistAndNotify();
}

export function setAllModChangesIncluded(included: boolean): void {
  entries = entries.map(e => ({ ...e, included }));
  persistAndNotify();
}

export function removeModChange(id: string): void {
  entries = entries.filter(e => e.id !== id);
  persistAndNotify();
}

export function markPluginSavedInLedger(pluginName: string): void {
  const lower = pluginName.toLowerCase();
  let changed = false;
  entries = entries.map(e => {
    if (e.pluginName?.toLowerCase() === lower && e.needsSave) {
      changed = true;
      return { ...e, needsSave: false, updatedAt: Date.now() };
    }
    return e;
  });
  if (changed) persistAndNotify();
}

export function clearModChanges(): void {
  entries = [];
  persistAndNotify();
}
