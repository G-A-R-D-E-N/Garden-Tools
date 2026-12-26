export type ModAction = 'create' | 'describe' | 'build' | 'compile' | 'pack' | 'deploy' | 'undeploy' | 'override';

export type ModRequest = {
  action: ModAction;
  root: string;
  dryRun: boolean;
  name?: string;
  plugin?: string;
  masters?: string[];
  loose?: boolean;
  target?: string;
  overwrite?: boolean;
  enable?: boolean;
  pluginsList?: string;
  sourcePlugin?: string;
  record?: string;
};

export type ModReport = {
  name: string;
  plugin: string;
  dryRun: boolean;
  sources: string[];
  scripts: string[];
  scriptSourceDir: string;
  scriptOutputDir: string;
  deployedTo: string;
  actions: { op: string; path: string; detail: string }[];
  notes: string[];
  compileReport?: string;
};

export type ModSourceFinding = {
  code: string;
  severity: string;
  record: string;
  subrecord: string;
  offset: number;
  target: string;
  message: string;
};

export type ModSourceReport = {
  plugin: string;
  records: number;
  missingMasters: string[];
  findings: ModSourceFinding[];
};

export type ModGitOperation = 'status' | 'init' | 'remote' | 'commit' | 'pull' | 'push';

export type ModGitReport = { repository: boolean; output: string };

export interface ModProjectHost {
  BrowseForFolder(title: string): Promise<string>;
  Defaults(): Promise<{ deployTarget: string; pluginsList: string }>;
  Run(request: ModRequest): Promise<ModReport>;
  Validate(sourceDir: string): Promise<ModSourceReport>;
  Git(folder: string, operation: ModGitOperation, message: string): Promise<ModGitReport>;
}
