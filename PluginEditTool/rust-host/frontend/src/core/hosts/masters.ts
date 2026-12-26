export interface MasterRow {
  index: number;
  name: string;
  size: number | null;
  used: boolean;
}
export interface MastersListResult {
  pluginName?: string;
  masters?: MasterRow[];
  light?: boolean;
  master?: boolean;
  localized?: boolean;
  dirty?: boolean;
  error?: string;
}

export interface MastersHost {
  GetPlugins(): Promise<string>;
  List(plugin: string): Promise<string>;

  Reorder(plugin: string, orderJson: string): Promise<string>;
  SetLight(plugin: string, light: boolean): Promise<string>;
  SetMaster(plugin: string, master: boolean): Promise<string>;
  CleanUnused(plugin: string, apply: boolean): Promise<string>;
  SavePlugin(plugin: string): Promise<string>;
}
