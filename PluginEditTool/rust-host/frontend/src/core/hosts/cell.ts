import type { CellAuthoringHost } from './cellAuthoring';

export type BaseObjectSort = 'editorId' | 'hexId' | 'name' | 'type' | 'modelPath' | 'plugin';
export type BaseObjectMatch = 'contains' | 'startsWith' | 'exact' | 'regex';
export type BaseObjectScope = 'editorId' | 'name' | 'hexId' | 'modelPath' | 'plugin';
export type SortDir = 'asc' | 'desc';

export interface BaseObjectQuery {
  type?: string;
  query?: string;
  scopes?: BaseObjectScope[];
  match?: BaseObjectMatch;
  activePlugin?: string;
  hideDeleted?: boolean;
  placeableWithModel?: boolean;
  sortBy?: BaseObjectSort;
  sortDir?: SortDir;
  offset?: number;
  limit?: number;
}

export interface PlacementTransform {
  x: number;
  y: number;
  z: number;
  rx: number;
  ry: number;
  rz: number;
}

export interface PlaceOptions {
  persistent?: boolean;
  initiallyDisabled?: boolean;
  scale?: number;
  editorId?: string;
}

export interface CellPasteItem {
  formKey: string;
  x: number;
  y: number;
  z: number;
  rx: number;
  ry: number;
  rz: number;
}

export interface CellPlacedReference {
  formKey: string;
  editorId?: string;
  recordType: string;
  baseType?: string;
  baseFormKey: string;
  baseEditorId?: string;
  modelPath: string | null;



  decalDiffuse?: string | null;
  decalWidth?: number | null;
  decalHeight?: number | null;





  scolParts?: {
    modelPath: string;
    placements: { x: number; y: number; z: number; rx: number; ry: number; rz: number; scale: number }[];
  }[] | null;
  actorParts?: string[] | null;
  actorPose?: { skeleton: string | null; idle: string | null; reason: string } | null;
  position: { x: number; y: number; z: number };
  rotation: { x: number; y: number; z: number };
  scale: number;
  isMarker?: boolean;
  persistent?: boolean;
  initiallyDisabled?: boolean;
  layer?: string | null;
  layerEditorId?: string;
  light?: CellLightData | null;
  primitive?: { type: number; bounds: { x: number; y: number; z: number }; color?: number[] } | null;
  spline?: CellSpline | null;
  splineConnections?: string[];
}
export interface CellSpline {
  slack: number;
  thickness: number;
  halfExtents: { x: number; y: number; z: number };
  windDetachedEnd: boolean | null;
}
export interface CellLightData {
  radius: number;
  color: { r: number; g: number; b: number };
  fade?: number | null;
  flags?: number;
  fov?: number;
  falloffExponent?: number;
  isSpot?: boolean;
  castsShadow?: boolean;
  ambientOnly?: boolean;
  offByDefault?: boolean;
  flicker?: boolean;
  pulse?: boolean;
  nonSpecular?: boolean;
}
export interface CellLightingData {
  ambient: [number, number, number];
  directional: [number, number, number];
  directionalRotationXY: number;
  directionalRotationZ: number;
  directionalFade: number;
  fogNearColor: [number, number, number];
  fogFarColor?: [number, number, number] | null;
  fogNear: number;
  fogFar: number;
  fogClipDistance?: number;
  fogPower?: number;
}
export interface CellTransform {
  x: number; y: number; z: number; rx: number; ry: number; rz: number;
}
export interface CellLockChange {
  level: number;
  key: string | null;
  flags: number;
}
export interface CellOwnershipChange {
  owner: string;
  noCrime: boolean;
  rank?: number | null;
}
export interface CellPrimitiveChange {
  bounds?: { x: number; y: number; z: number };
  color?: number[];
}
export interface CellEnableParentChange {
  parent: string;
  flags: number;
}
export interface CellLinkedReferenceChange {
  keyword: string | null;
  reference: string;
}
export interface CellTeleportChange {
  door: string;
  position: { x: number; y: number; z: number };
  rotation: { x: number; y: number; z: number };
  flags?: number;
  transitionInterior?: string | null;
}
export type CellFieldToken = number | string | null;
export type CellFieldSub = [string, ...CellFieldToken[]];
export interface CellScriptValueChange {
  script: number;
  property: number;
  element?: number;
  path?: number[];
  kind: 'object' | 'string' | 'int' | 'float' | 'bool';
  value: string | number | boolean;
  alias?: number;
}
export interface CellScriptArrayChange {
  script: number;
  property: number;
  path?: number[];
  op: 'append' | 'remove';
  index?: number;
  kind?: CellScriptValueChange['kind'];
  value?: string | number | boolean;
  alias?: number;
  members?: { name: string; type: string }[];
}
export type CellScriptStructureChange =
  | { op: 'addScript'; name: string; flags?: number }
  | { op: 'removeScript'; script: number }
  | { op: 'addProperty'; script: number; name: string; type: string; members?: { name: string; type: string }[] }
  | { op: 'removeProperty'; script: number; property: number };
export interface CellEditChanges {
  transform?: CellTransform;
  // The transform `transform` was edited from; parts left equal to it keep the value the patch holds.
  shownTransform?: CellTransform;
  enableParent?: CellEnableParentChange | null;
  linkedReferences?: CellLinkedReferenceChange[];
  teleport?: CellTeleportChange | null;
  scale?: number | null;
  editorId?: string;
  flags?: number;
  // The value `flags` was edited from; the host refuses the write when it is out of date.
  flagsFrom?: number;
  // `detailsToken` of the details a shown-value change was built from; the host refuses it when out of date.
  detailsToken?: string;
  lock?: CellLockChange | null;
  ownership?: CellOwnershipChange | null;
  primitive?: CellPrimitiveChange;
  openByDefault?: boolean;
  ignoredBySandbox?: boolean;
  fields?: Record<string, CellFieldSub[] | null>;
  scriptValues?: CellScriptValueChange[];
  scriptStructure?: CellScriptStructureChange[];
  scriptArrays?: CellScriptArrayChange[];
  paired?: CellPairedEdit[];
  layer?: string | null;
}
export interface CellPairedEdit {
  formKey: string;
  changes: CellEditChanges;
}
export type CellPropertyKind = 'scalar' | 'link' | 'colour' | 'flags' | 'text';
export type CellPropertyValue = number | string | number[] | string[] | null;
export interface CellPropertyDescriptor {
  name: string;
  label: string;
  kind: CellPropertyKind;
  minimum: number;
  maximum: number;
  multiple: boolean;
  targets: string[];
  readOnly?: boolean;
}
export type CellPropertyChanges = Record<string, CellPropertyValue>;
export interface WorldPropertyDescriptor {
  name: string;
  readOnly?: boolean;
  label: string;
  kind: CellPropertyKind;
  minimum: number;
  maximum: number;
  targets: string[];
}
export interface WorldPropertiesResult {
  formKey: string;
  values: Record<string, CellPropertyValue>;
  descriptors: WorldPropertyDescriptor[];
}
export type WorldPropertyChanges = Record<string, CellPropertyValue>;
export interface CellLandResult {
  cellFormKey: string;
  landFormKey: string;
  width: number;
  height: number;
  offset: number;
  heights: number[];
  source?: string | null;
}
export interface LandPaintPayload {
  colors?: number[];
  layers?: { base: boolean; quadrant: number; layer: number; texture: string | null; alpha?: number[] }[];
}
export interface CellPropertiesResult {
  cellFormKey: string;
  cellEditorId: string;
  values: Record<string, CellPropertyValue>;
  descriptors: CellPropertyDescriptor[];
  gridX?: number | null;
  gridY?: number | null;
}
export interface CellReferencesResult {
  cellFormKey?: string;
  cellEditorId?: string;
  cellName?: string;
  interior?: boolean;
  referenceCount?: number;
  withModelCount?: number;
  references?: CellPlacedReference[];
  lighting?: CellLightingData | null;
  error?: string;
}

export interface CellGeoBatchResult {
  count: number;
  geometry: Record<string, unknown>;
}



export interface CellSearchHit {
  FormKey: string;
  EditorID: string;
  Type: string;
  Plugin: string;
  Name: string;
}

export type CellKindFilter = 'all' | 'interior' | 'exterior';
export type CellSortBy = 'relevance' | 'editorId' | 'name' | 'worldspace' | 'grid' | 'plugin' | 'formKey';

export interface CellListQuery {
  query?: string;
  kind?: CellKindFilter;
  worldspace?: string;
  parentGroup?: string;
  plugin?: string;
  sortBy?: CellSortBy;
  sortDir?: SortDir;
  offset?: number;
  limit?: number;
}

export interface CellListItem {
  formKey: string;
  editorId: string;
  name: string;
  plugin: string;
  interior: boolean;
  persistent?: boolean;
  worldspaceFormKey: string | null;
  worldspaceEditorId: string;
  worldspaceName: string;
  locationFormKey?: string | null;
  locationEditorId?: string;
  locationName?: string;
  parentGroup?: string;
  gridX: number | null;
  gridY: number | null;
}

export interface CellGroupSummary {
  name: string;
  locationFormKey: string | null;
  worldspaceFormKey: string | null;
  interior: boolean;
  cellCount: number;
}

export interface CellWorldspaceSummary {
  formKey: string;
  editorId: string;
  name: string;
  cellCount: number;
}

export interface CellListResult {
  total: number;
  totalInteriors: number;
  totalExteriors: number;
  filtered: number;
  offset: number;
  limit: number;
  returned: number;
  worldspaces: CellWorldspaceSummary[];
  groups?: CellGroupSummary[];
  plugins: string[];
  partial?: boolean;
  items: CellListItem[];
}

export type WorldHeightmapOptions = {
  minX?: number;
  minY?: number;
  maxX?: number;
  maxY?: number;
  offset?: number;
  scale?: number;
  format?: 'png' | 'raw';
};

export type NavmeshAction = 'CreateNavmesh' | 'SetNavmeshGeometry' | 'GenerateNavmesh' | 'FinalizeNavmesh'
  | 'FindNavmeshCover' | 'SetNavmeshCover' | 'DropNavmeshToGround' | 'SinkNavmesh' | 'DeleteNavmesh';
type NavmeshEditHost = {
  [A in NavmeshAction]?: (patchPlugin: string, cellId: string, navmesh: string, paramsJson: string) => Promise<string>
};

export interface CellHost extends CellAuthoringHost, NavmeshEditHost {
  ListCells?(query: CellListQuery): Promise<string>;
  GetPlacedReferences(cellId: string): Promise<string>;

  GetPlacedReferencesAtGrid(worldspace: string, gridX: number, gridY: number): Promise<string>;
  GetReferenceDetails(formKey: string): Promise<string>;
  GetReferenceRelations?(formKey: string): Promise<string>;
  SearchWorldspaces(query: string, limit: number): Promise<string>;
  ResolveWorldspace(cellId: string): Promise<string>;
  ResolveWorldspaceId(worldspace: string): Promise<string>;

  GetGeometryBatch(relModelPathsJson: string): Promise<string>;
  GetPlugins(): Promise<string>;
  SearchCells(query: string, limit: number): Promise<string>;

  GetTexture(relModelPath: string, relTexPath: string): Promise<string>;

  GetGeometryBatchProgress(): Promise<string>;
  GetCollisionGeometry(modelPath: string): Promise<string>;




  SetPlacedReferenceTransform(formKey: string, patchPlugin: string,
    x: number, y: number, z: number, rx: number, ry: number, rz: number): Promise<string>;

  EditPlacedReference(formKey: string, patchPlugin: string, changes: CellEditChanges): Promise<string>;
  EditPlacedReferences(patchPlugin: string, edits: CellPairedEdit[]): Promise<string>;
  DeletePlacedReference(formKey: string, patchPlugin: string): Promise<string>;
  DeletePlacedReferences(patchPlugin: string, formKeys: string[]): Promise<string>;
  DuplicatePlacedReferences(patchPlugin: string, formKeys: string[]): Promise<string>;
  PlanCellCleanup?(cellFormKey: string, patchPlugin: string, mode: 'dedupe' | 'excess', maxCount?: number, byModel?: boolean): Promise<string>;
  ApplyCellCleanup?(cellFormKey: string, patchPlugin: string, mode: 'dedupe' | 'excess', maxCount?: number, byModel?: boolean): Promise<string>;
  DuplicatePlacedReference(formKey: string, patchPlugin: string, offset: CellTransform | null): Promise<string>;
  SetPlacedReferencesPersistent(formKeys: string[], patchPlugin: string, persistent: boolean): Promise<string>;
  PastePlacedReferences(patchPlugin: string, targetCell: string, items: CellPasteItem[]): Promise<string>;
  UndoCellEdit(patchPlugin: string): Promise<string>;
  RedoCellEdit(patchPlugin: string): Promise<string>;
  GetCellEditHistory(patchPlugin: string): Promise<string>;
  GetCellProperties(cellFormKey: string): Promise<string>;
  SetCellProperties(cellFormKey: string, patchPlugin: string, changes: CellPropertyChanges): Promise<string>;
  MoveCellToGrid(cellFormKey: string, patchPlugin: string, gridX: number, gridY: number): Promise<string>;
  GetCellLand(cellFormKey: string): Promise<string>;
  GetWorldTerrain?(worldspace: string, gridX: number, gridY: number, radius: number, maxLayers?: number): Promise<string>;
  GetDistantLand?(worldspace: string, level: number, originX: number, originY: number): Promise<string>;
  SetCellLand(cellFormKey: string, patchPlugin: string, heights: number[]): Promise<string>;
  ExportWorldHeightmap?(worldspace: string, path: string, options: WorldHeightmapOptions): Promise<string>;
  ImportWorldHeightmap?(worldspace: string, patchPlugin: string, path: string, options: WorldHeightmapOptions,
    apply: boolean): Promise<string>;
  GetCellLandPaint(cellFormKey: string): Promise<string>;
  GetLandTextureDiffuse(textureFormKey: string): Promise<string>;
  SetCellLandPaint(cellFormKey: string, patchPlugin: string, paint: LandPaintPayload): Promise<string>;
  GetWorldProperties(worldspaceFormKey: string): Promise<string>;
  SetWorldProperties(worldspaceFormKey: string, patchPlugin: string, changes: WorldPropertyChanges): Promise<string>;
  GetWorldRegions(worldspaceFormKey: string): Promise<string>;
  SetRegion(regionFormKey: string, patchPlugin: string, changes: Record<string, unknown>): Promise<string>;
  CreateRegion(worldspaceFormKey: string, patchPlugin: string, editorId: string): Promise<string>;
  GetCellSky(cellFormKey: string): Promise<string>;
  GetNavmeshInfo(cellId: string): Promise<string>;
  GetNavmeshVertices(navmesh: string, offset: number, limit: number): Promise<string>;
  GetNavmeshTriangles(navmesh: string, offset: number, limit: number): Promise<string>;
  GetNavmeshLinks(navmesh: string): Promise<string>;
  GetNavmeshAudit(worldOrCell: string, offset: number, limit: number): Promise<string>;
  ListBaseObjects(query: BaseObjectQuery): Promise<string>;
  PlaceReference(patchPlugin: string, cellId: string, baseFormKey: string, transform: PlacementTransform,
    options: PlaceOptions): Promise<string>;
  PlaceReferences(patchPlugin: string, cellId: string, placementsJson: string, options: PlaceOptions): Promise<string>;
  CheckNavmesh?(navmesh: string): Promise<string>;
}
