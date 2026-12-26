export interface RecordFlagRow {
  bit: number;
  name: string;
  set: boolean;
  editable: boolean;
}
export interface RecordFlagsResult {
  formKey: string;
  signature: string;
  flags: number;
  rows: RecordFlagRow[];
}
export interface RecordFlagBitsResult {
  changed: number;
  unchanged: number;
  skipped: { formKey: string; reason: string }[];
  message: string;
}
export interface VwdFromMeshesResult {
  applied: boolean;
  candidates: number;
  changed: number;
  formKeys: string[];
  alreadyVisibleWhenDistant: number;
  baseHasNoDistantMesh: number;
  inInteriorCells: number;
  baseHasNoVisibleWhenDistantFlag: number;
  unresolved: number;
  message: string;
}

export interface RecordsHost {
  GetRecordFlags(plugin: string, formKey: string): Promise<string>;
  GetSchemaTables?(): Promise<string>;
  SetRecordFlagBits(plugin: string, formKeys: string[], bit: number, value: boolean): Promise<string>;
  SetVwdFromMeshes(plugin: string, apply: boolean, formKeys?: string[]): Promise<string>;
}
