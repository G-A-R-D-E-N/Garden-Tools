export type DetectedLocation = {
  configured: string;
  detected: string;
  effective: string;
  exists: boolean;
  source: 'custom' | 'env' | 'auto' | 'derived' | 'bundled' | 'missing';
};

export type DetectedToolLocations = Partial<Record<
  'fallout4Path' | 'dataFolder' | 'mo2Instance' | 'newPluginFolder' | 'previsOutputFolder' |
  'ckWikiPath' | 'ffmpegPath' | 'xwmaEncodePath' | 'pronunciationDictionaryPath' | 'papyrusCompilerPath' | 'archive2Path' |
  'imageUpscalerPath',
  DetectedLocation
>>;

export interface SettingsHost {
  DetectToolLocations?: () => Promise<string>;
  GetSettings(): Promise<string>;
  SaveSettings(json: string): Promise<string>;
  BrowseFolder(title: string, current: string): Promise<string>;
  BrowseFile(title: string, filter: string, current: string): Promise<string>;
  TestClaude(path: string): Promise<string>;
  TestOpenCode?: (path: string) => Promise<string>;
  OpenCodeAuthStatus?: (path: string) => Promise<string>;
  ListOpenCodeModels?: (path: string) => Promise<string>;
  LoginOpenCode?: (path: string) => Promise<string>;
  InstallOpenCodeMcp?: (model?: string, mode?: string) => Promise<string>;
  GetPapyrusLspCommand?: () => Promise<string>;
}

export interface InstalledBuildInfo {
  currentVersion: string;
  currentCommit: string;
  radicleAbi: string;
}

export interface UpdateCheckResult {
  currentVersion: string;
  latestVersion: string;
  updateAvailable: boolean;
  releaseUrl: string;
  releaseNotes: string;
  assetName: string;
  assetUrl: string;
  metadataUrl: string;
  radicleAbi: string;
  currentCommit?: string;
  repository?: string;
}

export interface UpdateDownloadResult {
  stagedZipPath: string;
  sha256: string;
  version: string;
}

export interface UpdateApplyResult {
  scheduled: boolean;
  unsupported: boolean;
  message: string;
  stagingDir?: string;
  scriptPath?: string;
}

export interface UpdaterHost {
  GetInstalledInfo?: () => Promise<string>;
  CheckForUpdates(repository?: string): Promise<string>;
  DownloadAndVerifyUpdate(assetUrl: string, metadataUrl: string): Promise<string>;
  ApplyUpdateAndRestart(stagedZipPath: string, force?: boolean): Promise<string>;
}
