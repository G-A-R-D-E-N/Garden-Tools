export interface Mo2Status {
  loaded: boolean;
  stale: boolean;
  staleConfig?: boolean;
  staleLoadOrder?: boolean;
  pendingPlugins?: string[];
  profile?: string;
}

export interface AppInterop {
  BrowseForMo2Folder(): Promise<string>;
  OpenMo2Profile(instancePath: string, discardPending?: boolean): Promise<void>;
  LoadEnvironment(discardPending?: boolean): Promise<void>;
  LoadDataFolder(discardPending?: boolean): Promise<{ dataFolder: string; plugins: number; failedPlugins?: number; errors?: { plugin: string; error: string }[] }>;
  CancelLoad(): Promise<{ cancelled: boolean }>;
  GetMo2Status(): Promise<Mo2Status | string>;
  ReloadMo2Profile(discardPending?: boolean): Promise<Mo2Status | string>;
  ScanConflicts(): Promise<string>;
  ScanBrokenRefs(): Promise<string>;
  RefreshTree(): Promise<string>;
  GetPlugins(): Promise<string>;
  GetChildren(path: string): Promise<string>;
  OpenRecord(path: string): Promise<string>;
}
