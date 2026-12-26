import { getDataFiles } from '../core/backend';
import type { DataFilesQuery } from '../core/backend';

export type DataFileSource = { kind: 'loose' | 'archive'; label: string; path: string; winner: boolean };
export type DataFileRow = { path: string; provider: string; archive: string; size: number; sources?: DataFileSource[] };
export type DataFolderRow = { path: string; name: string; count: number };
export type DataProviderRow = { name: string; count: number };
export type DataFilesPage = {
  generation: number;
  entries: number;
  noData: boolean;
  namelessArchives: string[];
  truncated?: boolean;
  partial?: boolean;
  skippedArchives?: string[];
  total: number;
  matched: number;
  offset: number;
  directFiles: number;
  folders: DataFolderRow[];
  providers: DataProviderRow[];
  items: DataFileRow[];
};
export type OpenedDataFile = { path: string; diskPath: string; archived: boolean; provider: string; archive: string };

export function dataFilesAvailable(): boolean {
  return getDataFiles() !== undefined;
}

export function preloadDataFiles(): void {
  const host = getDataFiles();
  if (!host?.Status) return;
  void Promise.resolve(host.Status()).catch(() => {});
}

function hostOrThrow() {
  const host = getDataFiles();
  if (!host) throw new Error('The data file list needs the FO4IDE app.');
  return host;
}

function parseReply<T>(raw: unknown): T {
  const value = (typeof raw === 'string' ? JSON.parse(raw) : raw) as T & { error?: string };
  if (value && typeof value === 'object' && typeof value.error === 'string' && value.error) throw new Error(value.error);
  return value;
}

export async function queryDataFiles(query: DataFilesQuery): Promise<DataFilesPage> {
  const page = parseReply<Partial<DataFilesPage>>(await hostOrThrow().Query(query));
  return {
    generation: page.generation ?? 0,
    entries: page.entries ?? 0,
    noData: page.noData ?? false,
    namelessArchives: page.namelessArchives ?? [],
    truncated: page.truncated ?? false,
    partial: page.partial ?? false,
    skippedArchives: page.skippedArchives ?? [],
    total: page.total ?? 0,
    matched: page.matched ?? 0,
    offset: page.offset ?? 0,
    directFiles: page.directFiles ?? 0,
    folders: page.folders ?? [],
    providers: page.providers ?? [],
    items: page.items ?? [],
  };
}

// Constraint: an archived file comes back as an extracted copy, so a viewer must treat it as read-only and save elsewhere.
export async function materializeDataFile(path: string, source?: DataFileSource, overwrite = false): Promise<OpenedDataFile> {
  if (source?.kind === 'loose') return { path, diskPath: source.path, archived: false, provider: source.label, archive: '' };
  const host = hostOrThrow();
  return parseReply<OpenedDataFile>(await (source
    ? host.Materialize(path, source.kind, source.path, overwrite)
    : host.Materialize(path)));
}

export async function extractDataFile(path: string, source: DataFileSource, overwrite: boolean): Promise<string> {
  const reply = parseReply<{ outputPath: string }>(await hostOrThrow().Extract(path, source.kind, source.path, overwrite));
  return reply.outputPath;
}

export function sourceLabel(row: { provider: string; archive: string }): string {
  if (!row.archive) return row.provider;
  return row.provider ? `${row.provider} · ${row.archive}` : row.archive;
}
