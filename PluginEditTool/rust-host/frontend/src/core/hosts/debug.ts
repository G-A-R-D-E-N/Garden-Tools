export interface DebugChecksHost {
  List(): Promise<string>;
  Results(): Promise<string>;
  Tests(box: string, tier: string): Promise<string>;
  Start(kind: string, box: string, tier: string, test: string, base?: string): Promise<string>;
  Status(): Promise<string>;
  Cancel(): Promise<string>;
}

export interface DebugToolsHost {
  Context(): Promise<string>;
  List(): Promise<string>;
  Start(toolId: string, paramsJson: string): Promise<string>;
  Report(): Promise<string>;
  Status(): Promise<string>;
  Cancel(): Promise<string>;
}
