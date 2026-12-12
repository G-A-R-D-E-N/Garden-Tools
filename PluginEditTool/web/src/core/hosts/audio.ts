export interface AudioHost {
  BrowseForFile(title: string, filter: string): Promise<string>;
  BrowseForFolder(title: string): Promise<string>;
  BrowseForSave(title: string, filter: string): Promise<string>;


  ConvertToXwm(source: string, output: string, bitrateBps: number): Promise<string>;

  ConvertFromXwm(source: string, output: string, targetExt: string): Promise<string>;

  MakeFuz(audioSource: string, lipPath: string, fuzOutput: string, noLip: boolean): Promise<string>;

  ExtractFuz(fuzPath: string, xwmOutput: string, lipOutput: string, alsoWav: boolean): Promise<string>;

  GenerateLip(wavSource: string, text: string, output: string): Promise<string>;
  PreviewSound?(path: string): Promise<string>;
  OpenFolder(path: string): Promise<string>;
  StageDroppedFile(name: string, base64: string): Promise<string>;
}
