export type DetectedLocation = {
  configured: string;
  detected: string;
  effective: string;
  exists: boolean;
  source: 'custom' | 'env' | 'auto' | 'derived' | 'missing';
};

export type DetectedToolLocations = Partial<Record<
  'fallout4Path' | 'dataFolder' | 'mo2Instance' | 'newPluginFolder' | 'previsOutputFolder' |
  'ckWikiPath' | 'ffmpegPath' | 'xwmaEncodePath' | 'papyrusCompilerPath' | 'archive2Path',
  DetectedLocation
>>;

export interface SettingsHost {
  DetectToolLocations?: () => Promise<string>;
  GetSettings(): Promise<string>;
  SaveSettings(json: string): Promise<string>;
  BrowseFolder(title: string, current: string): Promise<string>;
  BrowseFile(title: string, filter: string, current: string): Promise<string>;
  TestClaude(path: string): Promise<string>;
}
