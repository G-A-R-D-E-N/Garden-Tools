import type { ReactNode } from 'react';
import type { CellHost, CellPlacedReference, CellPropertiesResult, CellReferencesResult } from '../../core/backend';
import type { CellGeoMap } from './viewport/cellGeometry';
import type { CellPlacementApi, CellSceneHost, CellTextureStats } from './viewport/CellViewport';
import CellViewportStage from './viewport/CellViewportStage';
import type { LightingSettings } from './viewport/cellLighting';
import type { CellSkyData } from './viewport/cellSky';
import { loadCellTexture } from './viewport/cellTextureLoad';
import { loadWorldTerrain } from './viewport/cellTerrain';
import type { NeighbourSource } from './viewport/cellNeighbours';
import type { CollisionGeo } from '../../util/collisionGeometry';
import type { BaseObjectItem } from '../../assetBrowser/placement/baseObjects';
import type { BaseObjectDragPayload } from '../../assetBrowser/placement/dragPayload';
import type { PlaceMode } from '../../assetBrowser/AssetBrowser';
import ContentDrawer from '../../assetBrowser/drawer/ContentDrawer';
import type { DrawerController } from '../../assetBrowser/drawer/useDrawerState';
import { dragStartLine } from './patch/dropDiagnostics';
import CellProgressBanner from './status/CellProgressBanner';
import type { GeoProgress } from './status/geoProgress';

export interface CellPanelStageProps {
  geoProgress: GeoProgress | null;
  status: string;
  busy: boolean;
  navmeshPanel: ReactNode;
  navmeshActive: boolean;
  setNavmeshShown: (shown: boolean) => void;
  result: CellReferencesResult | null;
  popped: boolean;
  popOut: () => void;
  dockBack: () => void;
  references: CellPlacedReference[];
  geometry: CellGeoMap;
  skyData: CellSkyData | null;
  lightSettings: LightingSettings;
  hiddenTypes: ReadonlySet<string>;
  viewHiddenRefs: ReadonlySet<string>;
  selected: CellPlacedReference | null;
  pickReference: (ref: CellPlacedReference | null) => void;
  hideSelected: (target?: CellPlacedReference | null) => void;
  unhideAll: () => void;
  toggleMarkers: () => void;
  deleteSelected: (target?: CellPlacedReference | null) => Promise<void>;
  duplicateSelected: (target?: CellPlacedReference | null) => Promise<void>;
  moveEnd: (ref: CellPlacedReference) => void;
  selectionSet: ReadonlySet<string>;
  selectMany: (keys: string[], primaryKey: string | null) => void;
  commitTransforms: (refs: CellPlacedReference[]) => void;
  cellProps: CellPropertiesResult | null;
  loadCollision: (modelPath: string) => Promise<CollisionGeo | null>;
  loadedWorldspace: string | null;
  cell: CellHost | undefined;
  neighbourSource: NeighbourSource;
  openReferenceDetails: (ref: CellPlacedReference) => void;
  openNeighbourReference: (ref: CellPlacedReference, grid: { x: number; y: number }) => void;
  onTextureStats: (s: CellTextureStats) => void;
  placementApiRef: React.MutableRefObject<CellPlacementApi | null>;
  placeFromDrop: (payload: BaseObjectDragPayload, point: { x: number; y: number; z: number }) => void;
  appendLog: (line: string) => void;
  previewItem: BaseObjectItem | null;
  attachScene: (host: CellSceneHost) => () => void;
  unavailable: boolean;
  noEnv: boolean;
  pickMode: 'cell' | 'grid';
  drawer: DrawerController;
  patchPlugin: string;
  placeAt: (items: BaseObjectItem[], mode: PlaceMode) => void;
  setPreviewItem: (item: BaseObjectItem | null) => void;
}

export function CellPanelStage(p: CellPanelStageProps) {
  return (
    <div className="papyrus-output nif-view-output cell-studio-stage">
      <CellProgressBanner progress={p.geoProgress} status={p.status} busy={p.busy} />
      {p.navmeshPanel}
      {p.result
        ? <CellViewportStage
            popped={p.popped}
            onPopOut={p.popOut}
            onDockBack={p.dockBack}
            references={p.references}
            geometry={p.geometry}
            lighting={p.result.lighting}
            skyData={p.skyData}
            lightSettings={p.lightSettings}
            loadTexture={loadCellTexture}
            hiddenTypes={p.hiddenTypes}
            hiddenRefs={p.viewHiddenRefs}
            selectedKey={p.selected?.formKey ?? null}
            onSelect={p.navmeshActive ? undefined : p.pickReference}
            onHideSelected={p.hideSelected}
            onUnhideAll={p.unhideAll}
            onToggleMarkers={p.toggleMarkers}
            onDeleteSelected={p.navmeshActive ? undefined : () => void p.deleteSelected()}
            onDuplicateSelected={p.navmeshActive ? undefined : () => void p.duplicateSelected()}
            onMoveEnd={p.moveEnd}
            selectedKeys={p.selectionSet}
            onSelectMany={p.navmeshActive ? undefined : p.selectMany}
            onTransformEnd={p.commitTransforms}
            cellGrid={p.cellProps && p.cellProps.gridX != null && p.cellProps.gridY != null ? { x: p.cellProps.gridX, y: p.cellProps.gridY } : null}
            waterHeight={typeof p.cellProps?.values.WaterHeight === 'number' ? p.cellProps.values.WaterHeight : null}
            loadCollision={p.loadCollision}
            worldspace={p.loadedWorldspace} loadTerrain={loadWorldTerrain} onShowNavmesh={p.setNavmeshShown}
            loadNeighbours={p.busy || !p.cell ? undefined : p.neighbourSource}
            onReferenceDoubleClick={p.navmeshActive ? undefined : p.openReferenceDetails} onNeighbourReferenceOpen={p.openNeighbourReference}
            onTextureStats={p.onTextureStats}
            placementApiRef={p.placementApiRef}
            onPlaceDrop={p.placeFromDrop} onDropLog={p.appendLog}
            previewItem={p.previewItem}
            onSceneReady={p.attachScene}
          />
        : (
          <div className="nif-view-empty">
            {p.unavailable ? 'Cell bridge unavailable.'
              : p.noEnv ? 'Load a modlist first, then pick a cell from the list.'
              : p.pickMode === 'grid' ? 'Pick a worldspace, enter its grid X/Y, and press Load Cell.'
              : 'Pick any cell from the browser on the left, or paste a FormKey/EditorID and press Load Cell.'}
          </div>
        )}
      <ContentDrawer
        drawer={p.drawer}
        activePlugin={p.patchPlugin || undefined}
        onPlace={p.placeAt}
        onPreview={p.setPreviewItem}
        onDragStart={count => p.appendLog(dragStartLine(count))}
      />
    </div>
  );
}
