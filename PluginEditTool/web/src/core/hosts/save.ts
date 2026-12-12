export interface SaveHeaderInfo {
  saveVersion: number;
  saveNumber: number;
  playerName: string;
  playerLevel: number;
  location: string;
  playtime: string;
  race: string;
  sex: number;
  currentXp: number;
  requiredXp: number;
  gameVersion: string;
  formVersion: number;
}

export interface SaveHealthMetrics {
  stringTableCount: number;
  stringTableCap: number;
  stringTableUsageRatio: number;
  stringTableBloated: boolean;
  pluginCount: number;
  lightPluginCount: number;
  missingPlugins: string[];
  missingLightPlugins: string[];
  scriptDefCount: number;
  scriptInstanceCount: number;
  unattachedInstanceCount: number;
  unattachedInstanceIds: number[];
  undefinedElementCount: number;
  activeThreadCount: number;
  changeFormCount: number;
  orphanChangeFormCount: number;
  globalVariableCount: number;
}

export type F4seCosaveStatus = 'missing' | 'valid' | 'corrupt';

export interface F4seCosaveInfo {
  status: F4seCosaveStatus;
  version: number;
  runtimeVersion: number;
  pluginCount: number;
  chunkCount: number;
}

export interface SavePluginEntry {
  name: string;
  isLight: boolean;
  index: number;
  missing: boolean;
}

export interface SaveScriptEntry {
  name: string;
  type: string;
  memberCount: number;
  instanceCount: number;
  unattachedCount: number;
  undefined: boolean;
}

export interface SaveStackFrame {
  scriptName: string;
  baseName: string;
  stateName: string;
  instructionPointer: number;
  ownerInstanceId: number;
  variableCount: number;
}

export interface SaveActiveThread {
  threadId: number;
  hasStack: boolean;
  stackFlags: number;
  frameCount: number;
  frames: SaveStackFrame[];
}

export interface SaveGlobalEntry {
  formId: number;
  formIdHex: string;
  value: number;
}

export interface SaveChangeFormEntry {
  index: number;
  formId: number;
  formIdHex: string;
  formType: number;
  changeFlags: number;
  version: number;
  storedLength: number;
  uncompressedLength: number;
  compressed: boolean;
  orphan: boolean;
}

export interface SaveAnalysis {
  path: string;
  fileSize: number;
  activeLoadOrderCount: number;
  header: SaveHeaderInfo;
  health: SaveHealthMetrics;
  f4se: F4seCosaveInfo;
  plugins: SavePluginEntry[];
  scripts: SaveScriptEntry[];
  activeThreads: SaveActiveThread[];
  globals: SaveGlobalEntry[];
  changeForms: SaveChangeFormEntry[];
  changeFormsTruncated: boolean;
}

export interface SaveGlobalEdit {
  formId: number;
  value: number;
}

export interface SaveCleanOptions {
  purgeUnattachedInstances: boolean;
  purgeUndefinedElements: boolean;
  purgeOrphanChangeForms: boolean;
  terminateThreadIds?: number[];
  globalEdits?: SaveGlobalEdit[];
  createBackup?: boolean;
  outputPath?: string;
}

export interface SaveCleanResult {
  dryRun: boolean;
  removedUnattachedInstances: number;
  removedUndefinedElements: number;
  terminatedThreads: number;
  removedOrphanChangeForms: number;
  editedGlobals: number;
  originalSize: number;
  cleanedSize: number;
  bytesSaved: number;
  backupCreated: boolean;
  outputPath: string;
  summary: string;
}

export interface SaveHost {
  BrowseForSave(initialPath?: string): Promise<string>;
  AnalyzeSave(path: string, activeLoadOrder?: string[]): Promise<SaveAnalysis>;
  PreviewClean(path: string, options: SaveCleanOptions): Promise<SaveCleanResult>;
  ApplyClean(path: string, options: SaveCleanOptions): Promise<SaveCleanResult>;
}
