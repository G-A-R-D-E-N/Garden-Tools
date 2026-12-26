export interface AssetCollectMissing {
  path: string;
  records: string[];
  recordCount: number;
  discovered: boolean;
}

export interface AssetCollectReport {
  plugin: string;
  nativeRecords: number;
  referenced: number;
  total: number;
  discovered: number;
  scripts: number;
  voiceFiles: number;
  packable: number;
  loose: number;
  archive: number;
  missing: number;
  unpackable: number;
  unusable: number;
  outsidePluginFolder: number;
  truncated: boolean;
  missingAssets: AssetCollectMissing[];
  unpackableAssets: { path: string; reason: string }[];
  unusablePaths: string[];
  outsideAssets: { path: string; source: string }[];
  warnings: string[];
  skippedArchives: number;
  modName: string;
  mainArchive: { name: string; entries: number };
  textureArchive: { name: string; entries: number };
  applied: boolean;
  note?: string;
  exported?: boolean;
  exportSkipped?: string;
  export?: { writtenFiles: { path: string; kind: string; entries?: number; bytes: number }[] };
}

export interface AssetOptimizeRow {
  path: string;
  kind: string;
  action: 'unchanged' | 'fixed' | 'generated_mips' | 'converted' | 'needs_mips' | 'failed';
  detail: string;
  checks: string[];
  written: boolean;
}

export interface AssetOptimizeReport {
  input: string;
  output: string;
  applied: boolean;
  nifFiles: number;
  ddsFiles: number;
  changed: number;
  written: number;
  unchanged: number;
  fixed: number;
  generatedMips: number;
  converted: number;
  needsMips: number;
  warnings?: string[];
  failed: number;
  truncated: boolean;
  items: AssetOptimizeRow[];
}

export interface AssetPipelineHost {
  CollectPlugin(
    plugin: string,
    outputDir: string,
    modName: string,
    apply: boolean,
    includeOtherRoots: boolean,
    limit: number,
  ): Promise<AssetCollectReport>;
  OptimizeFolder(
    inputDir: string,
    outputDir: string,
    nif: boolean,
    dds: boolean,
    apply: boolean,
    limit: number,
    compressTextures: boolean,
  ): Promise<AssetOptimizeReport>;
}
