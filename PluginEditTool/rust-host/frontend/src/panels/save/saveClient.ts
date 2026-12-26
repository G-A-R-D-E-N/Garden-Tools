import { getSave } from '../../core/backend';
import type {
  SaveAnalysis,
  SaveCleanOptions,
  SaveCleanResult,
  SaveHost,
} from '../../core/hosts/save';

export type InspectorTab = 'scripts' | 'threads' | 'globals' | 'plugins' | 'changeForms';

export type BloatSeverity = 'ok' | 'warning' | 'critical';

export function saveHost(): SaveHost {
  const host = getSave();
  if (!host) {
    throw new Error('Save cleaner host is unavailable');
  }
  return host;
}

export async function browseForSave(initialPath?: string): Promise<string> {
  const settings = window.chrome?.webview?.hostObjects?.settings;
  if (!settings?.BrowseFile) throw new Error('File dialogs are only available in the desktop shell');
  return settings.BrowseFile('Open save file', 'Fallout 4 saves|*.fos|All files|*.*', initialPath ?? '');
}

export async function analyzeSave(path: string, activeLoadOrder?: string[]): Promise<SaveAnalysis> {
  if (activeLoadOrder !== undefined) {
    return saveHost().AnalyzeSave(path, activeLoadOrder);
  }
  return saveHost().AnalyzeSave(path);
}

export async function previewClean(
  path: string,
  options: SaveCleanOptions,
  activeLoadOrder: string[],
): Promise<SaveCleanResult> {
  return saveHost().PreviewClean(path, options, activeLoadOrder);
}

export async function applyClean(
  path: string,
  options: SaveCleanOptions,
  activeLoadOrder: string[],
): Promise<SaveCleanResult> {
  return saveHost().ApplyClean(path, options, activeLoadOrder);
}

export function formatBytes(bytes: number): string {
  if (!Number.isFinite(bytes)) return '—';
  const abs = Math.abs(bytes);
  const sign = bytes < 0 ? '-' : '';
  if (abs < 1024) return `${sign}${abs} B`;
  if (abs < 1024 * 1024) return `${sign}${(abs / 1024).toFixed(1)} KB`;
  return `${sign}${(abs / (1024 * 1024)).toFixed(2)} MB`;
}

export function formatPlaytime(raw: string): string {
  const trimmed = raw.trim();
  if (!trimmed) return '';
  const match = /^(\d+d)\.?(\d+h)\.?(\d+m)(?:\..*)?$/i.exec(trimmed);
  if (match) return `${match[1]} ${match[2]} ${match[3]}`;
  return trimmed;
}

export function formatPluginIndex(index: number, isLight: boolean): string {
  if (isLight) {
    return `FE:${index.toString(16).toUpperCase().padStart(3, '0')}`;
  }
  return index.toString(16).toUpperCase().padStart(2, '0');
}

export function stringTableSeverity(ratio: number, bloated: boolean): BloatSeverity {
  if (bloated || ratio >= 0.9) return 'critical';
  if (ratio >= 0.7) return 'warning';
  return 'ok';
}

export interface SearchMatcher {
  match: (text: string) => boolean;
  error: string | null;
}

export function compileSearchMatcher(query: string, useRegex: boolean): SearchMatcher {
  const trimmed = query.trim();
  if (trimmed.length === 0) {
    return { match: () => true, error: null };
  }
  if (!useRegex) {
    const needle = trimmed.toLowerCase();
    return {
      match: (text: string) => text.toLowerCase().includes(needle),
      error: null,
    };
  }
  try {
    const regex = new RegExp(trimmed, 'i');
    return {
      match: (text: string) => regex.test(text),
      error: null,
    };
  } catch (err) {
    const message = err instanceof Error ? err.message : 'Invalid regular expression';
    return {
      match: () => false,
      error: message,
    };
  }
}
