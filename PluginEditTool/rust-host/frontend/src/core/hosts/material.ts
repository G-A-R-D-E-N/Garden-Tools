export interface MaterialField {
  name: string;
  section: 'material' | 'header';
  type: 'bool' | 'float' | 'int' | 'string' | 'color';
  value: string;
}
export interface MaterialInspectResult {
  fileName?: string;
  version?: number;
  fields?: MaterialField[];
  error?: string;
}

export interface MaterialHost {
  BrowseForFile(title: string, filter: string): Promise<string>;
  BrowseForFolder(title: string): Promise<string>;
  BrowseForSave(title: string, filter: string): Promise<string>;
  Inspect(path: string): Promise<string>;

  SetFields(path: string, fieldsJson: string, outPath: string, overwrite: boolean): Promise<string>;
  ToJson(path: string, outPath: string, overwrite: boolean): Promise<string>;
  FromJson(path: string, outPath: string, overwrite: boolean): Promise<string>;
  ConvertFolder(folder: string, direction: string, dryRun: boolean, overwrite: boolean): Promise<string>;
  UpgradePbr(source: string, output: string, dataFolder: string, dryRun: boolean, overwrite: boolean): Promise<string>;
  OpenFolder(path: string): Promise<string>;
  StageDroppedFile(name: string, base64: string): Promise<string>;
}
