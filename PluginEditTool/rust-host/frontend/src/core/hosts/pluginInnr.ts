export interface InnrExportReply {
  records: number;
  skipped: string[];
  json: unknown;
}

export interface PluginInnrHost {
  MergeInnr(sources: string, patchPlugin: string, apply: boolean): Promise<string>;
  ExportInnr(plugins: string): Promise<InnrExportReply | string>;
  ImportInnr(json: string, patchPlugin: string, apply: boolean): Promise<string>;
}
