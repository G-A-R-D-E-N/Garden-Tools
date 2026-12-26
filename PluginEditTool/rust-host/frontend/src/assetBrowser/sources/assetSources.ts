import type { HistoryEntry } from '../../core/hosts/records';

export interface SourceRow {
  label: string;
  detail: string;
}

export interface SourceList {
  winner: SourceRow | null;
  overridden: SourceRow[];
}

interface Provider {
  Kind?: string;
  Provider?: string;
  Container?: string;
  Inner?: string;
}

export function meshAssetPath(modelPath: string): string {
  const path = modelPath.trim().replace(/\//g, '\\');
  if (path === '') return '';
  return /^meshes\\/i.test(path) ? path : `Meshes\\${path}`;
}

export function recordSources(history: readonly HistoryEntry[]): SourceList {
  const rows = [...history]
    .sort((a, b) => b.LoadOrder - a.LoadOrder)
    .map(h => ({ label: h.Plugin, detail: h.Action }));
  return { winner: rows[0] ?? null, overridden: rows.slice(1) };
}

function providerRow(p: Provider): SourceRow {
  const name = (p.Container ?? '').split(/[\\/]/).pop() ?? '';
  if (p.Kind === 'ba2') return { label: name || p.Provider || 'archive', detail: 'BA2 archive' };
  return { label: p.Provider || name || 'loose', detail: 'loose file' };
}

export function parseAssetSources(raw: string): SourceList | null {
  let parsed: unknown;
  try {
    parsed = JSON.parse(raw);
  } catch {
    return null;
  }
  if (typeof parsed !== 'object' || parsed === null) return null;
  const reply = parsed as { Found?: boolean; Winner?: Provider; Others?: Provider[] };
  if (!reply.Found || !reply.Winner) return { winner: null, overridden: [] };
  return {
    winner: providerRow(reply.Winner),
    overridden: Array.isArray(reply.Others) ? reply.Others.map(providerRow) : [],
  };
}
