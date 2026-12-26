export interface AudioHost {
  BrowseForFile(title: string, filter: string): Promise<string>;
  BrowseForFolder(title: string): Promise<string>;
  BrowseForSave(title: string, filter: string): Promise<string>;


  ConvertToXwm(source: string, output: string, bitrateBps: number, overwrite?: boolean): Promise<string>;

  ConvertFromXwm(source: string, output: string, overwrite?: boolean): Promise<string>;

  MakeFuz(lipPath: string, xwmPath: string, fuzOutput: string, overwrite?: boolean): Promise<string>;

  ExtractFuz(fuzPath: string, outDir: string, overwrite?: boolean): Promise<string>;

  GenerateLip(wavSource: string, text: string, output: string, overwrite?: boolean, seconds?: number): Promise<string>;
  PreviewSound?(path: string): Promise<string>;
  OpenFolder(path: string): Promise<string>;
  StageDroppedFile(name: string, base64: string): Promise<string>;
}
