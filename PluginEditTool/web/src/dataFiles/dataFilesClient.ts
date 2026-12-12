import { getDataFiles } from '../core/backend';
import type { DataFilesQuery } from '../core/backend';

export type DataFileRow = { path: string; provider: string; archive: string; size: number };
export type DataFolderRow = { path: string; name: string; count: number };
export type DataProviderRow = { name: string; count: number };
export type DataFilesPage = {
  generation: number;
  entries: number;
  noData: boolean;
  namelessArchives: string[];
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
export async function materializeDataFile(path: string): Promise<OpenedDataFile> {
  return parseReply<OpenedDataFile>(await hostOrThrow().Materialize(path));
}

export function sourceLabel(row: { provider: string; archive: string }): string {
  if (!row.archive) return row.provider;
  return row.provider ? `${row.provider} · ${row.archive}` : row.archive;
}
