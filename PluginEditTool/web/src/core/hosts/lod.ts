export interface LodHost {
  Worlds(pluginPaths: string, dataDir: string, archivePaths: string): Promise<string>;
  Plan(pluginPaths: string, dataDir: string, archivePaths: string, ledgerText: string): Promise<string>;
  Preview(pluginPaths: string, dataDir: string, archivePaths: string,
          world: string, level: number, x: number, y: number, object: boolean): Promise<string>;
  Commit(ledgerText: string, commitText: string): Promise<string>;
  Generate(pluginPaths: string, dataDir: string, archivePaths: string,
           ledgerText: string, apply: boolean): Promise<string>;
  GenerateWorld(pluginPaths: string, dataDir: string, archivePaths: string,
                world: string, ledgerText: string, apply: boolean): Promise<string>;
  GenerateScoped(pluginPaths: string, dataDir: string, archivePaths: string, world: string,
                 ledgerText: string, apply: boolean, levelMin: number, levelMax: number): Promise<string>;
  Progress(): Promise<string>;
  CancelScoped(): void;
  Verify(pluginPaths: string, dataDir: string, archivePaths: string, ledgerText: string): Promise<string>;
  VerifyWorld(pluginPaths: string, dataDir: string, archivePaths: string, world: string,
              ledgerText: string): Promise<string>;
  Candidates(pluginPaths: string, dataDir: string, archivePaths: string, world: string, level: number): Promise<string>;
}
