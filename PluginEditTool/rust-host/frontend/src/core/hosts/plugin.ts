export interface ModGroupItem {
  file: string;
  crcs: string[];
  optional: boolean;
  target: boolean;
  source: boolean;
  forbidden: boolean;
  ignoreOrder: boolean;
  ignoreOrderInBlock: boolean;
  loaded?: boolean;
  currentCrc?: string | null;
}

export interface ModGroupMessage { level: string; text: string }

export interface ModGroup {
  name: string;
  enabled: boolean;
  items: ModGroupItem[];
  source?: 'file' | 'profile';
  valid?: boolean;
  present?: number;
  active?: boolean;
  messages?: ModGroupMessage[];
}

export interface ModGroupHide { source: string; target: string }

export interface ModGroupsState {
  profile: string;
  groups: ModGroup[];
  hides: ModGroupHide[];
  text: string;
  imported?: number;
  changedGroups?: number;
}

export interface BatchRemapRow {
  line: number;
  from: string;
  to: string;
  ok: boolean;
  result?: string;
  error?: string;
}

export interface BatchRemapResult {
  entries: BatchRemapRow[];
  messages: string[];
  failed: number;
  dryRun: boolean;
}

export interface PluginHost {
  GetModGroups(): Promise<ModGroupsState>;
  SetModGroups(groups: ModGroup[]): Promise<ModGroupsState>;
  ImportModGroups(text: string, replace: boolean): Promise<ModGroupsState>;
  UpdateModGroupCrcs(name: string, add: boolean, update: boolean): Promise<ModGroupsState>;
  CreateDeltaPatch(older: string, newer: string, patch: string, apply: boolean): Promise<string>;
  BatchChangeReferencingRecords(list: string, patch: string, apply: boolean, cap: number): Promise<BatchRemapResult>;
}
