export interface ModRow {
  name: string;
  enabled: boolean;
  unmanaged: boolean;
  separator: boolean;
}

export interface ModPluginRow {
  name: string;
  enabled: boolean;
}

export interface ModInstanceState {
  instanceDir: string;
  gamePath: string;
  dataDir: string;
  modsDir: string;
  overwriteDir: string;
  profile: string;
  selectedProfile: string;
  profiles: string[];
  mods: ModRow[];
  plugins: ModPluginRow[];
  deployedProfile: string | null;
}

export interface ModInstallResult { name: string; root: string; files: number }
export interface FomodChoice { step: number; group: number; options: number[] }
export interface FomodPlanOption {
  index: number;
  name: string;
  description: string;
  image: string;
  type: string;
  selected: boolean;
  locked: boolean;
}
export interface FomodPlanGroup { index: number; name: string; type: string; options: FomodPlanOption[] }
export interface FomodPlanView {
  root: string;
  moduleName: string;
  moduleImage: string;
  blocked: string;
  steps: { index: number; name: string; groups: FomodPlanGroup[] }[];
  files: number;
  errors: string[];
  warnings: string[];
}
export interface ModDeployReport { linked: number; copied: number; replaced: number; warnings: string[] }
export interface ModUndeployReport { removed: number; restored: number; movedToOverwrite: number; warnings: string[] }
export interface ModLaunchPlan { executable: string; workingDir: string; scriptExtender: boolean }

export interface ModVfsRun { processId: number; executable: string; links: number; warnings: string[] }

export interface ModPackCandidate {
  mod: string;
  root: string;
  stem: string;
  general: string[];
  textures: string[];
  skipReason: string;
}

export interface CkMergeResult {
  cells: number;
  skipped: number;
  addedMasters: string[];
  warnings: string[];
  backup: string;
}

export interface CkStatus {
  job: string | null;
  running: boolean;
  exitCode?: number | null;
  outputs?: { path: string; written: boolean }[];
  warnings?: string[];
}

export interface ModsHost {
  CreateInstance(instanceDir: string, gamePath: string): Promise<unknown>;
  ReadInstance(instanceDir: string, profile: string): Promise<ModInstanceState>;
  SelectProfile(instanceDir: string, profile: string): Promise<unknown>;
  CreateProfile(instanceDir: string, profile: string, copyFrom: string): Promise<unknown>;
  DeleteProfile(instanceDir: string, profile: string): Promise<unknown>;
  InstallMod(instanceDir: string, source: string, name: string, subfolder: string, replace: boolean,
    ignoreFomod: boolean): Promise<ModInstallResult>;
  FomodOpen(instanceDir: string, profile: string, source: string): Promise<FomodPlanView>;
  FomodPlan(instanceDir: string, profile: string, choices: FomodChoice[]): Promise<FomodPlanView>;
  FomodInstall(instanceDir: string, profile: string, name: string, replace: boolean,
    choices: FomodChoice[]): Promise<ModInstallResult>;
  FomodClose(): Promise<unknown>;
  RemoveMod(instanceDir: string, name: string): Promise<unknown>;
  SetModEnabled(instanceDir: string, profile: string, name: string, enabled: boolean): Promise<unknown>;
  MoveMod(instanceDir: string, profile: string, name: string, offset: number): Promise<unknown>;
  SetPluginEnabled(instanceDir: string, profile: string, name: string, enabled: boolean): Promise<unknown>;
  MovePlugin(instanceDir: string, profile: string, name: string, offset: number): Promise<unknown>;
  Deploy(instanceDir: string, profile: string, copyOnly: boolean): Promise<ModDeployReport>;
  Undeploy(instanceDir: string): Promise<ModUndeployReport>;
  Launch(instanceDir: string): Promise<ModLaunchPlan>;
  LaunchVfs(instanceDir: string, profile: string): Promise<ModVfsRun>;
  ScanMassPack(instanceDir: string): Promise<{ mods: ModPackCandidate[] }>;
  SetAside(instanceDir: string, mod: string, files: string[]): Promise<{ moved: number }>;
  WriteArchlist(sourceDir: string, output: string): Promise<{ files: number }>;
  CkStart(job: string, plugin: string, outputDir: string): Promise<{ running: boolean; warnings: string[] }>;
  CkStatus(): Promise<CkStatus>;
  CkCancel(): Promise<CkStatus>;
  CkRestore(): Promise<{ folder: string; restored: number; moved: number }>;
  CkMerge(kind: 'precombined' | 'previs', plugin: string): Promise<CkMergeResult>;
}
