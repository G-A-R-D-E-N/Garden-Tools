import type * as THREE from 'three';
import type { BaseObjectDragPayload, BaseObjectItem, PaintStroke } from './cellViewportInteraction';
import type {
  CellGeoMap, CellLightingData, CellPlacedReference, CellSkyData, CellTextureStats, CollisionGeo, LightingSettings,
  NeighbourSource,
} from './cellViewportScene';
import type { useCellWorld } from './useCellWorld';

export type CellWorld = ReturnType<typeof useCellWorld>;

export type SavedView = { position: THREE.Vector3; target: THREE.Vector3; near: number; far: number };

export type CellSceneHost = {
  scene: THREE.Scene;
  camera: THREE.Camera;
  canvas: HTMLCanvasElement;
  controls: { enabled: boolean };
  worldCenter: THREE.Vector3;
  paneActive: () => boolean; focus?: (formKey: string) => void;
};

export type CellPlacementApi = {
  pointAt: (clientX: number, clientY: number) => { x: number; y: number; z: number } | null;
  viewCentre: () => { x: number; y: number; z: number };
  cursorPoint: () => { x: number; y: number; z: number } | null;
  groundAt: (x: number, y: number) => number | null;
  setPaint: (stroke: PaintStroke | null) => void;
};

export type CellViewportProps = {
  references: CellPlacedReference[];
  lighting?: CellLightingData | null;
  skyData?: CellSkyData | null;
  lightSettings: LightingSettings;
  geometry: CellGeoMap;
  loadTexture?: (modelPath: string, relTexPath: string) => Promise<string>;
  onTextureStats?: (stats: CellTextureStats) => void;
  hiddenTypes?: ReadonlySet<string>;
  hiddenRefs?: ReadonlySet<string>;
  selectedKey?: string | null;
  onSelect?: (ref: CellPlacedReference | null) => void;
  onHideSelected?: () => void;
  onUnhideAll?: () => void;
  onToggleMarkers?: () => void;
  onDeleteSelected?: () => void;
  onDuplicateSelected?: () => void;
  onMoveEnd?: (ref: CellPlacedReference) => void;
  onReferenceDoubleClick?: (ref: CellPlacedReference) => void;
  placementApiRef?: { current: CellPlacementApi | null };
  onPlaceDrop?: (payload: BaseObjectDragPayload, point: { x: number; y: number; z: number }) => void;
  onDropLog?: (line: string) => void;
  previewItem?: BaseObjectItem | null;
  selectedKeys?: ReadonlySet<string>;
  onSelectMany?: (keys: string[], primaryKey: string | null) => void;
  onTransformEnd?: (refs: CellPlacedReference[]) => void;
  cellGrid?: { x: number; y: number } | null;
  waterHeight?: number | null;
  loadCollision?: (modelPath: string) => Promise<CollisionGeo | null>;
  onSceneReady?: (host: CellSceneHost) => () => void;
  onShowNavmesh?: (show: boolean) => void;
  worldspace?: string | null;
  loadTerrain?: (worldspace: string, gridX: number, gridY: number, radius: number) => Promise<string>;
  loadNeighbours?: NeighbourSource;
  onNeighbourReferenceOpen?: (ref: CellPlacedReference, grid: { x: number; y: number }) => void;
};
