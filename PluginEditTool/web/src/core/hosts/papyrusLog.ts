export type PapyrusLogLevel = 'info' | 'warning' | 'error';

export interface PapyrusLogFrame {
  descriptor: string;
  formId: number | null;
  script: string;
  function: string;
  sourceFile: string;
  line: number;
}

export interface PapyrusLogGroup {
  level: PapyrusLogLevel;
  category: string;
  title: string;
  hint: string;
  message: string;
  count: number;
  firstLine: number;
  lastLine: number;
  firstTime: string;
  lastTime: string;
  stack: PapyrusLogFrame[];
  scripts: string[];
  formIds: number[];
}

export type PapyrusLogScriptStatus = 'loose' | 'archive' | 'missing' | 'invalid' | 'unchecked';

export interface PapyrusLogScript {
  name: string;
  status: PapyrusLogScriptStatus;
  archive: string;
  shadowsArchive: boolean;
}

export type PapyrusLogFormStatus = 'resolved' | 'created' | 'outsideLoadOrder' | 'recordMissing';

export interface PapyrusLogForm {
  raw: number;
  status: PapyrusLogFormStatus;
  formKey: string;
  signature: string;
  editorId: string;
  winnerPlugin: string;
  deleted: boolean;
  overrideCount: number;
}

export interface PapyrusLogReport {
  lines: number;
  errors: number;
  warnings: number;
  info: number;
  droppedEvents: number;
  groups: PapyrusLogGroup[];
  scripts: PapyrusLogScript[];
  forms: PapyrusLogForm[];
  scriptsChecked: boolean;
  warningsText: string[];
  unreadableArchives: string[];
  truncated: boolean;
}

export interface ScriptArchiveCopy {
  archive: string;
  size: number;
  archiveModifiedUnix: number;
}

export interface ScriptShadow {
  script: string;
  looseFile: string;
  looseSize: number;
  looseModifiedUnix: number;
  archiveCopies: ScriptArchiveCopy[];
  identical: boolean | null;
}

export interface ScriptShadowReport {
  scriptsFolderFound: boolean;
  looseScripts: number;
  archivesChecked: number;
  unreadableArchives: string[];
  scanError: string;
  shadows: ScriptShadow[];
}

export interface PapyrusLogHost {
  AnalyzeLog(logPath: string, text: string): Promise<PapyrusLogReport>;
  ScriptShadows(): Promise<ScriptShadowReport>;
}
