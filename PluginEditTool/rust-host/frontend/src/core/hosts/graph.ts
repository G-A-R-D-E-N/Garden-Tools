export interface GraphHost {

  GetCorePalette(): Promise<string>;

  SearchPalette(kind: string, query: string, scriptFilter: string, limit: number): Promise<string>;

  GetNodeSignature(nodeType: string): Promise<string>;

  ValidateGraph(documentJson: string): Promise<string>;

  CompileToSource(documentJson: string): Promise<string>;

  CompileToPex(documentJson: string, outputDirectory: string): Promise<string>;
  LoadGraph(path: string): Promise<string>;

  LoadScript(path: string): Promise<string>;
  SaveGraph(path: string, documentJson: string): Promise<string>;
  BrowseForGraph(save: boolean): Promise<string>;

  BrowseForScript(): Promise<string>;

  Refresh(): Promise<void>;
}
