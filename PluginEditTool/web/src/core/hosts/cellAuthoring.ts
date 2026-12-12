export type BatchScope = 'references' | 'cell' | 'loaded';

export interface BatchTargetsRequest {
  scope: BatchScope;
  references?: string[];
  cell?: string;
  matchBase?: string;
}

export interface BatchAction {
  replaceBase?: string;
  enableParent?: { parent: string; flags: number } | null;
  layer?: string | null;
  persistent?: boolean;
}

export interface BatchRequest extends BatchTargetsRequest {
  action: BatchAction;
}

export interface BatchPreview {
  matched: number;
  cells: number;
  limit: number;
  overLimit: boolean;
  sample: string[];
}

export interface BatchApplyResult {
  plugin: string;
  matched: number;
  changed: number;
  skipped: string[];
}

export type CollectionKind = 'scol' | 'pkin';

export interface CollectionRequest {
  kind: CollectionKind;
  references: string[];
  cell?: string;
  matchBase?: string;
  pivot?: { x: number; y: number; z: number } | null;
  editorId?: string;
  replaceMembers?: boolean;
}

export interface CollectionPlanResult {
  cell: string;
  pivot: { x: number; y: number; z: number };
  members: { reference: string; base: string; baseType: string }[];
  refused: string[];
  skipped: string[];
}

export interface CollectionCreateResult {
  plugin: string;
  record: string;
  cell: string;
  replacement: string;
  members: number;
  skipped: string[];
}

export type AuthoredKind = 'room' | 'portal' | 'occlusionPlane' | 'occlusionBox' | 'multibound' | 'primitive';

export interface AuthoredRequest {
  cell: string;
  kind: AuthoredKind;
  transform: { x: number; y: number; z: number; rx: number; ry: number; rz: number };
  base?: string;
  size?: { x: number; y: number; z: number };
  color?: [number, number, number, number];
  primitiveType?: number;
  width?: number;
  height?: number;
  roomA?: string;
  roomB?: string;
  editorId?: string;
}

export interface AuthoredResult {
  plugin: string;
  reference: string;
  base: string;
  references?: string[];
}

export interface MultiboundRequest {
  multibound: string | null;
  references: string[];
}

export interface MultiboundResult {
  plugin: string;
  changed: number;
  skipped: string[];
}

export interface WorkshopRequest {
  workbench: string;
  primitive?: string;
  location?: string;
  primitiveBase?: string;
  size?: { x: number; y: number; z: number };
}

export interface WorkshopIssue {
  code: string;
  message: string;
  fixable: boolean;
  fixed: boolean;
}

export interface WorkshopReportResult {
  issues: WorkshopIssue[];
  keywords: { name: string; required: boolean; found: boolean }[];
  linkedPrimitive?: string;
  location?: string;
  plugin?: string;
  changed?: boolean;
}

export type BlueprintSkipReason =
  'bad_value' | 'unsupported_id' | 'plugin_missing' | 'record_missing' | 'not_placeable' | 'no_cell';

export interface BlueprintSkippedItem {
  index: number;
  name: string;
  pluginName: string;
  formId: string;
  reason: BlueprintSkipReason;
}

export interface BlueprintImportResult {
  dryRun: boolean;
  plugin: string;
  settlementName: string;
  cellFormKey: string;
  interior: boolean;
  itemCount: number;
  placeCount: number;
  skippedCount: number;
  skippedByReason: Partial<Record<BlueprintSkipReason, number>>;
  connectedObjectsSkipped: number;
  extraDataSkipped: number;
  skipped: BlueprintSkippedItem[];
  listTruncated: boolean;
  created?: number;
}

export interface CellAuthoringHost {
  FindPlacedBatchTargets?(request: BatchTargetsRequest): Promise<string>;
  ApplyPlacedBatch?(patchPlugin: string, request: BatchRequest): Promise<string>;
  PlanCollection?(request: CollectionRequest): Promise<string>;
  CreateCollection?(patchPlugin: string, request: CollectionRequest): Promise<string>;
  CreateAuthoredReference?(patchPlugin: string, request: AuthoredRequest): Promise<string>;
  ApplyMultibound?(patchPlugin: string, request: MultiboundRequest): Promise<string>;
  ValidateWorkshopSetup?(request: WorkshopRequest): Promise<string>;
  ApplyWorkshopSetup?(patchPlugin: string, request: WorkshopRequest): Promise<string>;
  ImportSettlementBlueprint?(blueprintPath: string, patchPlugin: string, cellId: string, dryRun: boolean): Promise<string>;
}
