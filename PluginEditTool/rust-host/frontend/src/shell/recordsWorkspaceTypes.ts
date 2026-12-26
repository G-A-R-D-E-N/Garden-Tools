import type { ConflictMatrix } from '../core/backend';

export interface OpenRecordItem {
  title: string;
  plugin: string;
  matrix: ConflictMatrix;
  tabKey?: string;
}

export const recordTabId = (record: OpenRecordItem): string => record.tabKey ?? record.matrix.FormKey;

export interface McpLiveMsg {
  Tool: string;
  Plugin: string;
  Record: string;
  Field: string;
  Summary: string;
  IsWrite: boolean;
  ts: number;
  isNew?: boolean;
}
