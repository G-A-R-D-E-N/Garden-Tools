import { useRef } from 'react';
import * as THREE from 'three';
import type { CellToolSettings } from '../../../util/cellToolSettings';
import type { GizmoMode, PaintStroke } from './cellViewportInteraction';
import type {
  CellLightRig, CellPlacedReference, GhostController, InstanceRef, MeshEntry, NifShape, SkyDome, TexHost,
} from './cellViewportScene';
import type { CellViewportProps, SavedView } from './cellViewportTypes';

type CameraApi = {
  setOrbitTarget: (key: string | null) => void;
  viewCentre: () => { x: number; y: number; z: number };
};

export function useViewportRefs(
  props: CellViewportProps, tools: CellToolSettings, setTools: (next: CellToolSettings) => void, paneActive: boolean,
) {
  return {
    mountRef: useRef<HTMLDivElement>(null),
    texHostRef: useRef<TexHost | null>(null),
    rendererRef: useRef<THREE.WebGLRenderer | null>(null),
    geometryCacheRef: useRef(new Map<NifShape, THREE.BufferGeometry>()),
    onSelectRef: useRef(props.onSelect),
    onHideSelectedRef: useRef(props.onHideSelected),
    onUnhideAllRef: useRef(props.onUnhideAll),
    onToggleMarkersRef: useRef(props.onToggleMarkers),
    onDeleteSelectedRef: useRef(props.onDeleteSelected),
    onDuplicateSelectedRef: useRef(props.onDuplicateSelected),
    onMoveEndRef: useRef(props.onMoveEnd),
    onPlaceDropRef: useRef(props.onPlaceDrop),
    onDropLogRef: useRef(props.onDropLog),
    onSelectManyRef: useRef(props.onSelectMany),
    onTransformEndRef: useRef(props.onTransformEnd),
    selectedKeysRef: useRef(props.selectedKeys),
    cellGridRef: useRef(props.cellGrid),
    waterHeightRef: useRef(props.waterHeight),
    loadCollisionRef: useRef(props.loadCollision),
    toolsRef: useRef(tools),
    setToolsRef: useRef(setTools),
    modeApiRef: useRef<(mode: GizmoMode) => void>(() => {}),
    applyToolsRef: useRef<() => void>(() => {}),
    selectionSyncRef: useRef<() => void>(() => {}),
    overlaysRebuildRef: useRef<() => void>(() => {}),
    selectedKeyRef: useRef(props.selectedKey),
    hiddenRefsRef: useRef(props.hiddenRefs),
    onReferenceDoubleClickRef: useRef(props.onReferenceDoubleClick),
    onNeighbourReferenceOpenRef: useRef(props.onNeighbourReferenceOpen),
    lightSettingsRef: useRef(props.lightSettings),
    lightRigRef: useRef<CellLightRig | null>(null),
    skyDomeRef: useRef<SkyDome | null>(null),
    sceneRadiusRef: useRef(50),
    paneActiveRef: useRef(paneActive),
    setLoopActiveRef: useRef<(active: boolean) => void>(() => {}),
    onSceneReadyRef: useRef(props.onSceneReady),
    meshEntriesRef: useRef<MeshEntry[]>([]),
    refByKeyRef: useRef<Map<string, CellPlacedReference>>(new Map()),
    keyToInstancesRef: useRef<Map<string, InstanceRef[]>>(new Map()),
    cameraApiRef: useRef<CameraApi | null>(null),
    gizmoAttachRef: useRef<((key: string | null) => void) | null>(null),
    ghostRef: useRef<GhostController | null>(null),
    paintRef: useRef<PaintStroke | null>(null),
    worldCenterRef: useRef(new THREE.Vector3()),
    savedViewRef: useRef<SavedView | null>(null),
    gizmoModeRef: useRef<GizmoMode>('translate'),
    orbitKeyRef: useRef<string | null>(null),
  };
}

export type ViewportRefs = ReturnType<typeof useViewportRefs>;

export function syncViewportRefs(
  refs: ViewportRefs, props: CellViewportProps, tools: CellToolSettings,
  setTools: (next: CellToolSettings) => void, paneActive: boolean,
): void {
  refs.onSceneReadyRef.current = props.onSceneReady;
  refs.paneActiveRef.current = paneActive;
  refs.setLoopActiveRef.current(paneActive);
  refs.lightSettingsRef.current = props.lightSettings;
  refs.onReferenceDoubleClickRef.current = props.onReferenceDoubleClick;
  refs.onNeighbourReferenceOpenRef.current = props.onNeighbourReferenceOpen;
  refs.onSelectRef.current = props.onSelect;
  refs.onHideSelectedRef.current = props.onHideSelected;
  refs.onUnhideAllRef.current = props.onUnhideAll;
  refs.onToggleMarkersRef.current = props.onToggleMarkers;
  refs.onDeleteSelectedRef.current = props.onDeleteSelected;
  refs.onDuplicateSelectedRef.current = props.onDuplicateSelected;
  refs.onMoveEndRef.current = props.onMoveEnd;
  refs.onPlaceDropRef.current = props.onPlaceDrop;
  refs.onDropLogRef.current = props.onDropLog;
  refs.onSelectManyRef.current = props.onSelectMany;
  refs.onTransformEndRef.current = props.onTransformEnd;
  refs.selectedKeysRef.current = props.selectedKeys;
  refs.cellGridRef.current = props.cellGrid;
  refs.waterHeightRef.current = props.waterHeight;
  refs.loadCollisionRef.current = props.loadCollision;
  refs.toolsRef.current = tools;
  refs.setToolsRef.current = setTools;
  refs.selectedKeyRef.current = props.selectedKey;
  refs.hiddenRefsRef.current = props.hiddenRefs;
}

export function releaseViewportResources({ texHostRef, geometryCacheRef, rendererRef }: ViewportRefs): void {
  texHostRef.current?.cache.dispose();
  texHostRef.current = null;
  for (const g of geometryCacheRef.current.values()) g.dispose();
  geometryCacheRef.current.clear();
  rendererRef.current?.dispose();
  rendererRef.current = null;
}
