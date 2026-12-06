export interface ArchiveEntry { path: string; size: number; }
export interface ArchiveListResult {
  archiveName?: string;
  totalCount?: number;
  shownCount?: number;
  truncated?: boolean;
  entries?: ArchiveEntry[];
  error?: string;
}

export type ArchiveFilterMode = 'simple' | 'wildcard' | 'regex';

export interface ArchiveCompareResult {
  archiveA?: string;
  archiveB?: string;
  added?: string[];
  removed?: string[];
  changed?: string[];
  identicalCount?: number;
  error?: string;
}

export interface ArchiveHost {
  BrowseForFile(title: string, filter: string): Promise<string>;
  BrowseForFolder(title: string): Promise<string>;
  BrowseForSave(title: string, filter: string): Promise<string>;
  List(archivePath: string, filter: string, limit: number, filterMode: ArchiveFilterMode): Promise<string>;
  ExtractFile(archivePath: string, innerPath: string, outPath: string): Promise<string>;

  ExtractSelected(archivePath: string, innerPathsJson: string, outDir: string, overwrite?: boolean): Promise<string>;
  ExtractAll(archivePath: string, outDir: string, filter: string, limit: number, filterMode: ArchiveFilterMode, overwrite?: boolean): Promise<string>;
  Compare(archivePathA: string, archivePathB: string): Promise<string>;

  Pack(sourcePathsJson: string, outputBa2: string, format: string, rootDir: string, compress: boolean): Promise<string>;
  OpenFolder(path: string): Promise<string>;
}
