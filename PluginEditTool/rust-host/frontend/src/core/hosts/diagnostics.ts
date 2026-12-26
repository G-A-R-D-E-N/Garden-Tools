export type CrashSeverity = 'info' | 'low' | 'medium' | 'high';

export interface CrashObjectRef {
  section: string;
  location: string;
  type: string;
  name: string;
  file?: string;
  flags?: string;
  scripts?: string[];
  modifiedBy?: string[];
  line: number;
}

export interface CrashFormId {
  raw: number;
  logPlugin: string;
  local: number;
  formKey: string;
  status: 'resolved' | 'slotNotInLog' | 'pluginNotLoaded' | 'recordMissing';
  labelled: boolean;
  signature: string;
  editorId: string;
  winnerPlugin: string;
  deleted: boolean;
  overrideCount: number;
  objects: CrashObjectRef[];
}

export interface CrashAsset {
  path: string;
  status: 'resolved' | 'missing' | 'unchecked';
  objects: CrashObjectRef[];
}

export interface CrashModule {
  name: string;
  kind: 'game' | 'f4sePlugin' | 'system' | 'graphicsWrapper' | 'other';
  crashModule: boolean;
  frames: number;
}

export interface CrashFinding {
  heuristic: string;
  severity: CrashSeverity;
  title: string;
  explanation: string;
  subject: string;
}

export interface CrashSystemSpecs {
  os: string;
  cpu: string;
  gpus: string[];
  memory: string;
  entries: { label: string; value: string }[];
}

export interface CrashLogModule {
  name: string;
  base: string;
  path: string;
}

export interface CrashAnalysis {
  /** The host analyzed only the header and suspects; the other lists are empty, not clean. */
  reduced?: boolean;
  recognized: boolean;
  gameVersion: string;
  logger: string;
  loggerVersion: string;
  exception: string;
  accessDetail: string;
  crashAddress: string;
  crashModule: string;
  crashOffset: string;
  callStack: { index: number; address: string; module: string; offset: string; text: string }[];
  logPlugins: { slot: string; light: boolean; name: string }[];
  f4sePlugins: { name: string; version: string }[];
  formIds: CrashFormId[];
  assets: CrashAsset[];
  assetsChecked: boolean;
  modules: CrashModule[];
  pluginDiff: { missingNow: string[]; addedSince: string[]; reordered: string[] };
  loadOrderLoaded?: boolean;
  findings: CrashFinding[];
  signatures?: CrashFinding[];
  system?: CrashSystemSpecs;
  logModules?: CrashLogModule[];
  warnings: string[];
}

export interface DiagnosticsHost {
  AnalyzeCrashLog(logPath: string, text: string): Promise<CrashAnalysis>;
}
