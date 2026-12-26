export interface DataFilesQuery {
  extensions?: string[];
  folder?: string;
  text?: string;
  provider?: string;
  offset?: number;
  limit?: number;
  refresh?: boolean;
  conflictsOnly?: boolean;
}

export interface DataFilesHost {
  Query(query: DataFilesQuery): Promise<string>;
  Materialize(path: string, sourceKind?: string, providerPath?: string, overwrite?: boolean): Promise<string>;
  Extract(path: string, sourceKind: string, providerPath: string, overwrite: boolean): Promise<string>;
  Status(): Promise<string>;
  Refresh(): Promise<string>;
}
