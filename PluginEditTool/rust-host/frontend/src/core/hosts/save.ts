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

/** What the save's plugins were compared against; `available` is false when nothing fitted and `reason` says why. */
export interface SavePluginCheck {
  available: boolean;
  source: string;
  reason: string | null;
  /** The names compared against; cleaning is given these back. */
  loadOrder: string[];
}

export interface SaveAnalysis {
  path: string;
  fileSize: number;
  fingerprint?: string;
  activeLoadOrderCount: number;
  pluginCheck: SavePluginCheck;
  header: SaveHeaderInfo;
  health: SaveHealthMetrics;
  f4se: F4seCosaveInfo;
  plugins: SavePluginEntry[];
  scripts: SaveScriptEntry[];
  activeThreads: SaveActiveThread[];
  globals: SaveGlobalEntry[];
  changeForms: SaveChangeFormEntry[];
  changeFormsTruncated: boolean;
  unavailableSections?: string[];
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
  expectedFingerprint?: string;
  /** The list passed back is the installed load order, so a clean is refused once that order calls other plugins missing. */
  loadOrderIsInstalled?: boolean;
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
  PreviewClean(path: string, options: SaveCleanOptions, activeLoadOrder: string[]): Promise<SaveCleanResult>;
  ApplyClean(path: string, options: SaveCleanOptions, activeLoadOrder: string[]): Promise<SaveCleanResult>;
}
