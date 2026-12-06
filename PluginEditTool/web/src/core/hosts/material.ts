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
  Inspect(path: string): Promise<string>;

  SetFields(path: string, fieldsJson: string, outPath: string): Promise<string>;
  OpenFolder(path: string): Promise<string>;
  StageDroppedFile(name: string, base64: string): Promise<string>;
}
