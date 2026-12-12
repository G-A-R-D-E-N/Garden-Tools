export interface DataFilesQuery {
  extensions?: string[];
  folder?: string;
  text?: string;
  provider?: string;
  offset?: number;
  limit?: number;
  refresh?: boolean;
}

export interface DataFilesHost {
  Query(query: DataFilesQuery): Promise<string>;
  Materialize(path: string): Promise<string>;
  Status(): Promise<string>;
  Refresh(): Promise<string>;
}
