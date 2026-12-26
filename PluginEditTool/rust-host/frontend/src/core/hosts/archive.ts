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

export type ArchiveCompressionMode = 'perType' | 'all' | 'none';

export interface ArchivePackOptions {
  shareData: boolean;
  splitMb: number;
  compression: ArchiveCompressionMode;
}

export interface ArchiveInfoResult {
  archiveName?: string;
  type?: 'GNRL' | 'DX10';
  typeLabel?: string;
  version?: number;
  hasNameTable?: boolean;
  flags?: string[];
  fileSize?: number;
  entryCount?: number;
  chunkCount?: number;
  compressedChunks?: number;
  storedChunks?: number;
  sharedChunks?: number;
  sharedBytes?: number;
  packedBytes?: number;
  unpackedBytes?: number;
  error?: string;
}

export interface ArchiveIdenticalGroup {
  size: number;
  count: number;
  paths: string[];
}

export interface ArchiveIdenticalResult {
  archiveName?: string;
  groupCount?: number;
  duplicateFiles?: number;
  wastedBytes?: number;
  groups?: ArchiveIdenticalGroup[];
  error?: string;
}

export interface ArchiveEditInput {
  relativePath: string;
  sourcePath?: string;
  remove?: boolean;
}

export interface ModExportPluginInput {
  name: string;
  sourcePath: string;
}

export interface ModExportAssetInput {
  sourcePath: string;
  relativePath: string;
}

export interface ModExportRequest {
  modName: string;
  outputDir: string;
  format: 'ba2' | 'loose';
  compress: boolean;
  shareData?: boolean;
  splitMb?: number;
  compressionMode?: ArchiveCompressionMode;
  overwrite: boolean;
  forceGameDataOverride?: boolean;
  plugins: ModExportPluginInput[];
  assets: ModExportAssetInput[];
}

export interface ModExportWrittenFile {
  path: string;
  kind: 'plugin' | 'loose' | 'ba2-main' | 'ba2-textures';
  entries?: number;
  bytes: number;
  sharedChunks?: number;
  sharedBytes?: number;
}

export interface ModExportResult {
  ok?: boolean;
  modName?: string;
  format?: 'ba2' | 'loose';
  outputDir?: string;
  pluginCount?: number;
  mainArchiveCount?: number;
  textureArchiveCount?: number;
  looseFileCount?: number;
  totalBytes?: number;
  sharedBytes?: number;
  writtenFiles?: ModExportWrittenFile[];
  error?: string;
}

export interface FolderFileEntry {
  sourcePath: string;
  relativePath: string;
  bytes: number;
}

export interface FolderFilesResult {
  folder?: string;
  files?: FolderFileEntry[];
  error?: string;
}

export type TextureSeverity = 'error' | 'warning' | 'info';

export interface TextureFinding {
  code: string;
  severity: TextureSeverity;
  archive: string;
  path: string;
  message: string;
}

export interface TextureScanResult {
  texturesScanned?: number;
  archivesScanned?: number;
  errors?: number;
  warnings?: number;
  infos?: number;
  truncated?: boolean;
  largeDimension?: number;
  findings?: TextureFinding[];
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
  Preview?(archivePath: string, innerPath: string): Promise<string>;
  RewriteVersion?(archivePath: string, outputPath: string, version: number, overwrite?: boolean): Promise<string>;

  Pack(sourcePathsJson: string, outputBa2: string, format: string, rootDir: string, compress: boolean, forceGameDataOverride?: boolean, overwrite?: boolean, optionsJson?: string): Promise<string>;
  Info?(archivePath: string): Promise<string>;
  FindIdentical?(archivePath: string): Promise<string>;
  Edit?(archivePath: string, editsJson: string, outputBa2: string, optionsJson: string, forceGameDataOverride?: boolean, overwrite?: boolean): Promise<string>;
  ExportMod?(requestJson: string): Promise<string>;
  ListFolderFiles?(folderPath: string, rootDir?: string): Promise<string>;
  OpenFolder(path: string): Promise<string>;
  ScanTextures?(rootsLines: string, modFolder: string, pluginPath: string, limit: number, largeDimension: number): Promise<string>;
}
