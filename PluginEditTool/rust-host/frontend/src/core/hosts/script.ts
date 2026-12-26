export interface ScriptHost {
  Start(options: Record<string, unknown>): Promise<unknown>;
  Poll(runId: string, cursor: number): Promise<unknown>;
  Stop(runId: string): Promise<unknown>;
  ListScripts(): Promise<unknown>;
  ReadScript(file: string, origin: string): Promise<unknown>;
  SaveScript(file: string, text: string): Promise<unknown>;
  DeleteScript(file: string, origin: string): Promise<unknown>;
}
