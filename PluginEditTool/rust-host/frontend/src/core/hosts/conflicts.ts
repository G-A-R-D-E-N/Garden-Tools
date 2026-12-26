export type ScalarPresentation =
  | { kind: 'enum'; names: { value: number; name: string }[] }
  | { kind: 'flags'; names: { bit: number; name: string }[] };

export interface ConflictFieldRow {
  Field: string;
  DisplayLabel: string;
  Level: number;
  Values: string[];
  Editable?: boolean[];
  Differs: boolean;
  Statuses: string[];
  Severity: string;
  Kind: 'Value' | 'Flag' | 'FormID';
  Group: string;
  GroupLabel: string;
  IsSummary: boolean;
  HasChildren: boolean;
  EditKind: 'Text' | 'Bool' | 'Enum' | 'Ref';
  EnumOptions: string[] | null;
  RefType: string | null;
  RefTypes: string | null;
  Presentation?: ScalarPresentation;
}

export type UseKind = 'Cell' | 'Quest' | 'LeveledList' | 'Script' | 'Other';
export interface RefByEntry { Plugin: string; FormKey: string; EditorID: string; Type: string; Kind?: UseKind; Via?: string[]; Refs?: number; }
export interface RecordProblem { Code?: string; Detail?: string; Severity: string; Description: string; }
export interface SearchHit { FormKey: string; EditorID: string; Type: string; Plugin: string; }

export interface BulkTarget { plugin: string; formKey: string }

export interface ElementActions {
  canCreate?: boolean;
  canAdd: boolean;
  templates: string[];
  elementType: string;
  canRemove: boolean;
  canMoveUp: boolean;
  canMoveDown: boolean;
  canClear: boolean;
  canReset?: boolean;
  canChangeMember?: boolean;
  count: number;
  error?: string;
}

export interface ConditionDto {
  _native?: { ctda: number[]; cis1: string | null; cis2: string | null };
  _edited?: string[];
  function: string;
  operator: string;
  value?: number;
  compareGlobal?: string;
  param1?: string | number;
  param2?: string | number;
  cis1?: string | null;
  cis2?: string | null;
  runOn?: string;
  reference?: string;
  flags?: string;
}
export interface ConflictMatrix {
  FormKey: string;
  EditorID: string;
  Type: string;
  Winner: string;
  Plugins: string[];
  Rows: ConflictFieldRow[];
  Level: string;
  HiddenByModGroup?: boolean[];
  FieldsUnavailable?: boolean;
}

export interface ConflictEntry {
  FormKey: string;
  EditorID: string;
  Type: string;
  Plugins: string[];
  Winner: string;
  InvolvesMod: boolean;
  HiddenByModGroup?: string[];
}

export interface FieldNode {
  key: string;
  label: string;
  value: string;
  values: Record<string, string>;
  editKind: "Text" | "Bool" | "Enum";
  enumOptions: string[] | null;
  isSummary: boolean;
  hasChildren: boolean;
  children: FieldNode[];
}
