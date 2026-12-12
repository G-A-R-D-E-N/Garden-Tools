import { useEffect, useLayoutEffect, useRef, useState } from 'react';
import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { TransformControls } from 'three/addons/controls/TransformControls.js';
import type { CellGeoMap } from './cellGeometry';
import type { CellLightingData, CellPlacedReference } from '../../../core/backend';
import {
  cellLightBase, fo4LightToThree, type LightingSettings, type PointLightPlan,
  bindCellLightOrbit, buildCellLightRig, buildLightMarkers, configureCellRenderer, setCellExposure,
  setLightWire, type CellLightRig,
} from './cellLighting';
import { applySkyFrame, buildSkyDome, type CellSkyData, type SkyDome } from './cellSky';
import { isMeshPickable } from './cellTextureLoad';
import { bindCellTextures, createTexHost, type CellTextureStats, type TexHost } from './cellTextureHost';
import type { NeighbourSource } from './cellNeighbours';
import { createWorldStreamCache, startWorldStream } from './cellWorldStream';
import { loadDistantLand } from './cellDistantLand';
import {
  buildCellMeshes, createBillboardUpdater, disposeSceneObjects, groupCellReferences, type MeshEntry, type NifShape,
} from './cellSceneMeshes';
import { cellEditKey } from '../../../util/cellEditKeys';
import { applyCellVisibility } from '../../../util/cellLayer';
import { applyHidden, applySelection, refRotation, refScale, type InstanceRef } from '../../../util/cellInstances';
import { GhostController, fetchGhostGeometry } from '../../../util/ghostMesh';
import type { BaseObjectItem } from '../../../assetBrowser/placement/baseObjects';
import type { BaseObjectDragPayload } from '../../../assetBrowser/placement/dragPayload';
import { attachDropTarget } from '../patch/cellDropTarget';
import { useIsPaneActive } from '../../../Shell/workbenchContext';
import { snapMove, angleSnapRadians } from '../../../util/cellSnap';
import { useCellToolSettings, withToolValue, type CellToolFlag } from '../../../util/cellToolSettings';
import {
  isMarqueeDrag, marqueeRect, mergeSelection, pointsInRect, primaryOf, toggleSelection, type ScreenPoint,
} from '../../../util/cellMarquee';
import { applyPivotDelta, poseKey, poseQuaternion, uniformScaleFactor, type RefPose } from '../../../util/cellGroupTransform';
import { DROP_LIFT, bottomOffsetOf, dropPositionZ, dropToGroundZ } from '../../../util/cellDropGround';
import { settleAll } from '../../../util/cellSettle';
import { attachPaintStroke, terrainMeshes, worldGroundAt, type PaintStroke } from './cellPaintStroke';
import { axisKeyOf, axisVisibility, cellViewKey, cellVisibilityKey, type AxisKey, type CellViewAction, type GizmoMode } from '../../../util/cellViewKeys';
import type { CollisionGeo } from '../../../util/collisionGeometry';
import { errorText } from '../../../core/errors';
import { buildCellBorders, buildLightRadii, buildWaterPlane, disposeOverlay, validWaterHeight, waterBounds } from './cellOverlays';
import { createCollisionOverlay, type CollisionOverlay } from './cellCollisionOverlay';
import CellViewportToolbar from './CellViewportToolbar';
import './CellViewportToolbar.css';

export type { CellTextureStats };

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

function createRenderer(): THREE.WebGLRenderer | null {
  try {
    return new THREE.WebGLRenderer({ antialias: true });
  } catch {
    return null;
  }
}

export default function CellViewport(
  { references, geometry, loadTexture, hiddenTypes, hiddenRefs, selectedKey, onSelect,
    onHideSelected, onUnhideAll, onToggleMarkers, onDeleteSelected, onDuplicateSelected,
    onMoveEnd, onTextureStats, lighting, lightSettings, onReferenceDoubleClick, placementApiRef, onPlaceDrop, onDropLog, previewItem,
    selectedKeys, onSelectMany, onTransformEnd, cellGrid, waterHeight, loadCollision,
    onSceneReady, skyData, worldspace, loadTerrain, loadNeighbours, onNeighbourReferenceOpen }: {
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
    worldspace?: string | null;
    loadTerrain?: (worldspace: string, gridX: number, gridY: number, radius: number) => Promise<string>;
    loadNeighbours?: NeighbourSource;
    onNeighbourReferenceOpen?: (ref: CellPlacedReference, grid: { x: number; y: number }) => void;
  }
) {
  const mountRef = useRef<HTMLDivElement>(null);
  const texHostRef = useRef<TexHost | null>(null);
  const rendererRef = useRef<THREE.WebGLRenderer | null>(null);
  const geometryCacheRef = useRef(new Map<NifShape, THREE.BufferGeometry>());
  const worldCacheRef = useRef(createWorldStreamCache());
  useEffect(() => () => {
    texHostRef.current?.cache.dispose();
    texHostRef.current = null;
    for (const g of geometryCacheRef.current.values()) g.dispose();
    geometryCacheRef.current.clear();
    rendererRef.current?.dispose();
    rendererRef.current = null;
  }, []);

  const onSelectRef = useRef(onSelect);
  const onHideSelectedRef = useRef(onHideSelected);
  const onUnhideAllRef = useRef(onUnhideAll);
  const onToggleMarkersRef = useRef(onToggleMarkers);
  const onDeleteSelectedRef = useRef(onDeleteSelected);
  const onDuplicateSelectedRef = useRef(onDuplicateSelected);
  const onMoveEndRef = useRef(onMoveEnd);
  const onPlaceDropRef = useRef(onPlaceDrop);
  const onDropLogRef = useRef(onDropLog);
  const onSelectManyRef = useRef(onSelectMany);
  const onTransformEndRef = useRef(onTransformEnd);
  const selectedKeysRef = useRef(selectedKeys);
  const cellGridRef = useRef(cellGrid);
  const waterHeightRef = useRef(waterHeight);
  const loadCollisionRef = useRef(loadCollision);
  const [tools, setTools] = useCellToolSettings();
  const toolsRef = useRef(tools);
  const setToolsRef = useRef(setTools);
  const [gizmoMode, setGizmoModeState] = useState<GizmoMode>('translate');
  const modeApiRef = useRef<(mode: GizmoMode) => void>(() => {});
  const applyToolsRef = useRef<() => void>(() => {});
  const selectionSyncRef = useRef<() => void>(() => {});
  const overlaysRebuildRef = useRef<() => void>(() => {});
  const selectedKeyRef = useRef(selectedKey);
  const hiddenRefsRef = useRef(hiddenRefs);
  const onReferenceDoubleClickRef = useRef(onReferenceDoubleClick);
  const onNeighbourReferenceOpenRef = useRef(onNeighbourReferenceOpen);
  const lightSettingsRef = useRef(lightSettings);
  const lightRigRef = useRef<CellLightRig | null>(null);
  const skyDomeRef = useRef<SkyDome | null>(null);
  const sceneRadiusRef = useRef(50);
  const paneActive = useIsPaneActive();
  const paneActiveRef = useRef(paneActive);
  const setLoopActiveRef = useRef<(active: boolean) => void>(() => {});
  const onSceneReadyRef = useRef(onSceneReady);
  useLayoutEffect(() => {
    onSceneReadyRef.current = onSceneReady;
    paneActiveRef.current = paneActive;
    setLoopActiveRef.current(paneActive);
    lightSettingsRef.current = lightSettings;
    onReferenceDoubleClickRef.current = onReferenceDoubleClick;
    onNeighbourReferenceOpenRef.current = onNeighbourReferenceOpen;
    onSelectRef.current = onSelect;
    onHideSelectedRef.current = onHideSelected;
    onUnhideAllRef.current = onUnhideAll;
    onToggleMarkersRef.current = onToggleMarkers;
    onDeleteSelectedRef.current = onDeleteSelected;
    onDuplicateSelectedRef.current = onDuplicateSelected;
    onMoveEndRef.current = onMoveEnd;
    onPlaceDropRef.current = onPlaceDrop;
    onDropLogRef.current = onDropLog;
    onSelectManyRef.current = onSelectMany;
    onTransformEndRef.current = onTransformEnd;
    selectedKeysRef.current = selectedKeys;
    cellGridRef.current = cellGrid;
    waterHeightRef.current = waterHeight;
    loadCollisionRef.current = loadCollision;
    toolsRef.current = tools;
    setToolsRef.current = setTools;
    selectedKeyRef.current = selectedKey;
    hiddenRefsRef.current = hiddenRefs;
  });
  const meshEntriesRef = useRef<MeshEntry[]>([]);
  const modelBBoxRef = useRef<Map<string, THREE.Box3>>(new Map());
  const scolBBoxRef = useRef<Map<string, THREE.Box3>>(new Map());
  const highlightRef = useRef<THREE.LineSegments | null>(null);
  const refByKeyRef = useRef<Map<string, CellPlacedReference>>(new Map());
  const keyToInstancesRef = useRef<Map<string, InstanceRef[]>>(new Map());
  const cameraApiRef = useRef<{
    focus: (key: string | null) => void; topDown: (key: string | null) => void;
    setOrbitTarget: (key: string | null) => void;
    pointAt: (clientX: number, clientY: number) => { x: number; y: number; z: number } | null;
    viewCentre: () => { x: number; y: number; z: number };
  } | null>(null);

  const gizmoAttachRef = useRef<((key: string | null) => void) | null>(null);
  const ghostRef = useRef<GhostController | null>(null);
  const paintRef = useRef<PaintStroke | null>(null);

  const worldCenterRef = useRef(new THREE.Vector3());
  const savedViewRef = useRef<{ position: THREE.Vector3; target: THREE.Vector3; near: number; far: number } | null>(null);
  const gizmoModeRef = useRef<GizmoMode>('translate');
  const orbitKeyRef = useRef<string | null>(null);

  useEffect(() => {
    const mount = mountRef.current;
    if (!mount) { savedViewRef.current = null; return; }
    let cancelled = false;

    const width = mount.clientWidth || 600;
    const height = mount.clientHeight || 400;

    const scene = new THREE.Scene();
    scene.background = new THREE.Color(0x17181c);

    const camera = new THREE.PerspectiveCamera(55, width / height, 0.1, 5_000_000);
    camera.up.set(0, 0, 1);

    const renderer = rendererRef.current ?? createRenderer();
    if (!renderer) { savedViewRef.current = null; return; }
    renderer.setSize(width, height);
    renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
    configureCellRenderer(renderer, lightSettingsRef.current);
    rendererRef.current = renderer;
    mount.appendChild(renderer.domElement);

    const controls = new OrbitControls(camera, renderer.domElement);
    controls.enableDamping = true;
    controls.dampingFactor = 0.08;

    const refByKey = new Map<string, CellPlacedReference>();
    for (const r of references) refByKey.set(r.formKey, r);
    const groups = groupCellReferences(references, geometry);
    const { posBounds, byModel } = groups;
    const worldCenter = posBounds.getCenter(new THREE.Vector3());
    worldCenterRef.current.copy(worldCenter);

    const sceneLights: PointLightPlan[] = [];
    for (const r of references) {
      if (!r.light) continue;
      const plan = fo4LightToThree(r.light, [
        r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z,
      ]);
      if (plan?.visible) sceneLights.push(plan);
    }

    const host = texHostRef.current ??= createTexHost();
    const textures = bindCellTextures(host, loadTexture, onTextureStats, () => cancelled);
    const geometryCache = geometryCacheRef.current;
    const {
      pickables, solidMeshes, meshEntries, modelBBox, scolBBox, keyToInstances, billboardGroups, disposables, addInstance,
    } = buildCellMeshes(scene, groups, geometry, worldCenter, geometryCache, loadTexture ? textures : null);
    const world = worldspace && loadTexture ? startWorldStream(scene, {
      worldspace, origin: worldCenter, cache: worldCacheRef.current, textures, loadTerrain, neighbours: loadNeighbours,
      loadDistant: loadTerrain ? loadDistantLand : undefined, camera,
      range: { objects: toolsRef.current.worldRange, distant: toolsRef.current.distantLand },
      skip: () => cellGridRef.current,
      onError: error => onDropLogRef.current?.(`x neighbour cell: ${errorText(error)}`),
    }) : null;

    const hlGeo = new THREE.EdgesGeometry(new THREE.BoxGeometry(1, 1, 1));
    const hlMat = new THREE.LineBasicMaterial({ color: 0x59d0ff, depthTest: false, transparent: true });
    const highlight = new THREE.LineSegments(hlGeo, hlMat);
    highlight.matrixAutoUpdate = false;
    highlight.visible = false;
    highlight.renderOrder = 999;
    scene.add(highlight);
    disposables.push(hlGeo, hlMat);

    meshEntriesRef.current = meshEntries;
    modelBBoxRef.current = modelBBox;
    scolBBoxRef.current = scolBBox;
    refByKeyRef.current = refByKey;
    highlightRef.current = highlight;
    keyToInstancesRef.current = keyToInstances;

    const size = posBounds.getSize(new THREE.Vector3());
    const radius = Math.max(size.x, size.y, size.z, 50);

    const lightRefs = references.filter(r => !!r.light);
    const lightMarkers = buildLightMarkers(lightRefs, worldCenter);
    if (lightMarkers) {
      lightMarkers.userData.refs = lightRefs;
      pickables.push(lightMarkers);
      lightRefs.forEach((r, i) => addInstance(lightMarkers, i, r, false));
    }
    const lightRig = buildCellLightRig(scene, cellLightBase(lighting, sceneLights, radius), worldCenter, lightMarkers);
    lightRigRef.current = lightRig;
    disposables.push(lightRig);
    const skyDome = buildSkyDome(scene);
    skyDomeRef.current = skyDome;
    sceneRadiusRef.current = radius;
    disposables.push(skyDome);

    const groundZ = posBounds.isEmpty() ? 0 : posBounds.min.z - worldCenter.z;
    const grid = new THREE.GridHelper(radius * 2.5, 24, 0x3a5a80, 0x2a2a30);
    grid.rotation.x = Math.PI / 2;
    grid.position.set(0, 0, groundZ);
    scene.add(grid);
    const axes = new THREE.AxesHelper(radius * 0.5);
    scene.add(axes);

    controls.target.set(0, 0, 0);
    camera.near = Math.max(radius / 500, 0.1);
    camera.far = radius * 50;
    camera.position.set(radius * 1.2, -radius * 1.4, radius * 0.9);
    camera.updateProjectionMatrix();
    controls.update();

    const transformControls = new TransformControls(camera, renderer.domElement);
    transformControls.size = 0.9;
    transformControls.setMode(gizmoModeRef.current);
    scene.add(transformControls.getHelper());
    const gizmoAnchor = new THREE.Object3D();
    scene.add(gizmoAnchor);

    const _giCurM = new THREE.Matrix4();
    const _giCurPos = new THREE.Vector3();
    const _giCurQuat = new THREE.Quaternion();
    const _giCurScale = new THREE.Vector3();
    const _giNewPos = new THREE.Vector3();
    const _giNewQuat = new THREE.Quaternion();
    const _giRefScale = new THREE.Vector3();
    const _giNewM = new THREE.Matrix4();
    const appliedScale = new Map<string, number>();
    const applyGizmoTransformToMesh = (formKey: string, r: CellPlacedReference) => {
      const entries = keyToInstances.get(formKey);
      if (!entries || !r) return;
      _giNewPos.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
      _giNewQuat.setFromEuler(refRotation(r.rotation.x, r.rotation.y, r.rotation.z));
      const wantScale = refScale(r.scale);
      const ratio = wantScale / (appliedScale.get(formKey) ?? refScale(refByKey.get(formKey)?.scale ?? 1));
      appliedScale.set(formKey, wantScale);
      const dirty = new Set<THREE.InstancedMesh>();
      for (const e of entries) {
        if (e.billboard) continue;
        if (e.local) {
          _giRefScale.setScalar(wantScale);
          _giNewM.compose(_giNewPos, _giNewQuat, _giRefScale);
          _giNewM.multiply(e.local);
        } else {
          e.mesh.getMatrixAt(e.id, _giCurM);
          _giCurM.decompose(_giCurPos, _giCurQuat, _giCurScale);
          _giNewM.compose(_giNewPos, _giNewQuat, _giCurScale.multiplyScalar(ratio));
        }
        e.mesh.setMatrixAt(e.id, _giNewM);
        dirty.add(e.mesh);
      }
      for (const m of dirty) m.instanceMatrix.needsUpdate = true;
    };

    const extraHighlights: THREE.LineSegments[] = [];
    const selectionKeys = (): string[] => {
      const primary = selectedKeyRef.current ?? null;
      const set = selectedKeysRef.current;
      const keys = set && set.size > 0 ? [...set].filter(k => refByKey.has(k)) : [];
      if (primary && refByKey.has(primary) && !keys.includes(primary)) return [primary];
      return keys.length > 0 ? keys : (primary && refByKey.has(primary) ? [primary] : []);
    };
    const syncHighlights = (poses?: ReadonlyMap<string, CellPlacedReference>) => {
      const source = poses ? new Map([...refByKey, ...poses]) : refByKey;
      const primary = selectedKeyRef.current ?? null;
      applySelection(highlight, modelBBox, source, primary, worldCenter, scolBBox);
      const extras = selectionKeys().filter(k => k !== primary);
      while (extraHighlights.length < extras.length) {
        const extra = new THREE.LineSegments(hlGeo, hlMat);
        extra.matrixAutoUpdate = false;
        extra.visible = false;
        extra.renderOrder = 999;
        scene.add(extra);
        extraHighlights.push(extra);
      }
      extraHighlights.forEach((h, i) => applySelection(h, modelBBox, source, extras[i] ?? null, worldCenter, scolBBox));
    };
    selectionSyncRef.current = () => syncHighlights();

    const commitTransforms = (refs: CellPlacedReference[]) => {
      if (refs.length === 0) return;
      if (onTransformEndRef.current) onTransformEndRef.current(refs);
      else for (const r of refs) onMoveEndRef.current?.(r);
    };

    const refPose = (r: CellPlacedReference): RefPose => ({ position: r.position, rotation: r.rotation, scale: r.scale });
    const worldOf = (p: THREE.Vector3) => ({ x: p.x + worldCenter.x, y: p.y + worldCenter.y, z: p.z + worldCenter.z });
    type DragStart = {
      members: Map<string, CellPlacedReference>; keys: Map<string, string>;
      pos: { x: number; y: number; z: number }; quat: THREE.Quaternion;
    };
    let dragStart: DragStart | null = null;
    let preview: Map<string, CellPlacedReference> | null = null;
    transformControls.addEventListener('objectChange', () => {
      const key = selectedKeyRef.current;
      const r = key ? refByKey.get(key) : undefined;
      if (!key || !r || !dragStart) return;
      const mode = gizmoModeRef.current;
      const t = toolsRef.current;
      let ratio = 1;
      if (mode === 'scale') {
        ratio = uniformScaleFactor(gizmoAnchor.scale);
        gizmoAnchor.scale.setScalar(ratio);
      } else if (mode === 'translate' && t.snapGrid) {
        const snapped = snapMove(dragStart.pos, worldOf(gizmoAnchor.position), t.space, dragStart.quat, t.gridSize);
        gizmoAnchor.position.set(snapped.x - worldCenter.x, snapped.y - worldCenter.y, snapped.z - worldCenter.z);
      }
      const next = new Map<string, CellPlacedReference>();
      const newPivot = { position: worldOf(gizmoAnchor.position), quaternion: gizmoAnchor.quaternion };
      for (const [k, orig] of dragStart.members) {
        const pose = applyPivotDelta(refPose(orig), { position: dragStart.pos, quaternion: dragStart.quat }, newPivot, ratio);
        const moved = { ...orig, position: pose.position, rotation: pose.rotation, scale: pose.scale };
        next.set(k, moved);
        applyGizmoTransformToMesh(k, moved);
      }
      preview = next;
      syncHighlights(next);
    });

    transformControls.addEventListener('mouseDown', () => {
      controls.enabled = false;
      preview = null;
      const key = selectedKeyRef.current;
      const r = key ? refByKey.get(key) : undefined;
      if (!key || !r) { dragStart = null; return; }
      const members = new Map<string, CellPlacedReference>();
      for (const k of selectionKeys()) {
        const ref = refByKey.get(k);
        if (ref) members.set(k, ref);
      }
      members.set(key, r);
      const keys = new Map<string, string>();
      for (const [k, ref] of members) keys.set(k, poseKey(refPose(ref)));
      dragStart = { members, keys, pos: worldOf(gizmoAnchor.position), quat: gizmoAnchor.quaternion.clone() };
    });
    transformControls.addEventListener('mouseUp', () => {
      controls.enabled = true;
      const drag = dragStart;
      dragStart = null;
      const moved = preview;
      preview = null;
      const key = selectedKeyRef.current;
      const r = key ? refByKey.get(key) : undefined;
      if (!drag) return;
      for (const k of drag.members.keys()) {
        const orig = refByKey.get(k);
        if (orig) applyGizmoTransformToMesh(k, orig);
      }
      syncHighlights();
      if (key && r) {
        gizmoAnchor.position.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
        gizmoAnchor.quaternion.setFromEuler(refRotation(r.rotation.x, r.rotation.y, r.rotation.z));
        gizmoAnchor.scale.set(1, 1, 1);
      }
      if (!moved) return;
      commitTransforms([...moved.values()].filter(p => poseKey(refPose(p)) !== drag.keys.get(p.formKey)));
    });

    const attachGizmoTo = (key: string | null) => {
      const r = key ? refByKey.get(key) : undefined;
      if (!r) { transformControls.detach(); return; }
      gizmoAnchor.position.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
      gizmoAnchor.quaternion.setFromEuler(refRotation(r.rotation.x, r.rotation.y, r.rotation.z));
      gizmoAnchor.scale.set(1, 1, 1);
      transformControls.attach(gizmoAnchor);
    };
    gizmoAttachRef.current = attachGizmoTo;

    const raycaster = new THREE.Raycaster();
    const ndc = new THREE.Vector2();
    let downX = 0, downY = 0, downT = 0;
    const onPointerDown = (e: PointerEvent) => { downX = e.clientX; downY = e.clientY; downT = e.timeStamp; };
    const pickHitAt = (clientX: number, clientY: number): { ref: CellPlacedReference; distance: number } | null => {
      const rect = renderer.domElement.getBoundingClientRect();
      ndc.x = ((clientX - rect.left) / rect.width) * 2 - 1;
      ndc.y = -((clientY - rect.top) / rect.height) * 2 + 1;
      raycaster.setFromCamera(ndc, camera);
      const hit = raycaster.intersectObjects(pickables.filter(isMeshPickable), false).find(h => h.instanceId != null);
      const ref = hit?.instanceId == null ? undefined : (hit.object.userData.refs as CellPlacedReference[] | undefined)?.[hit.instanceId];
      return hit && ref ? { ref, distance: hit.distance } : null;
    };
    const pickRefAt = (clientX: number, clientY: number) => pickHitAt(clientX, clientY)?.ref ?? null;
    const onPointerUp = (e: PointerEvent) => {
      if (transformControls.dragging || paintRef.current) return;
      if (e.button !== 0) return;
      if (Math.hypot(e.clientX - downX, e.clientY - downY) > 5 || e.timeStamp - downT > 400) return;
      const picked = pickRefAt(e.clientX, e.clientY);
      if ((e.ctrlKey || e.metaKey) && onSelectManyRef.current) {
        if (!picked) return;
        const next = toggleSelection(selectionKeys(), picked.formKey);
        onSelectManyRef.current(next, primaryOf(next, picked.formKey));
        return;
      }
      onSelectRef.current?.(picked);
    };
    const onRefDblClick = (e: MouseEvent) => {
      if (transformControls.dragging) return;
      const own = pickHitAt(e.clientX, e.clientY);
      const around = onNeighbourReferenceOpenRef.current ? world?.pickNeighbour(raycaster) : null;
      if (around && (!own || around.distance < own.distance)) {
        onNeighbourReferenceOpenRef.current?.(around.reference, around.grid);
        return;
      }
      const ref = own?.ref;
      if (!ref) return;
      onSelectRef.current?.(ref);
      onReferenceDoubleClickRef.current?.(ref);
    };
    renderer.domElement.addEventListener('pointerdown', onPointerDown);
    renderer.domElement.addEventListener('pointerup', onPointerUp);
    renderer.domElement.addEventListener('dblclick', onRefDblClick);
    let pointerX = -1, pointerY = -1;
    const onPointerMove = (e: PointerEvent) => { pointerX = e.clientX; pointerY = e.clientY; };
    renderer.domElement.addEventListener('pointermove', onPointerMove);

    let spaceHeld = false;
    const refScreenPoints = (): ScreenPoint[] => {
      const rect = renderer.domElement.getBoundingClientRect();
      const hidden = hiddenRefsRef.current;
      const v = new THREE.Vector3();
      const points: ScreenPoint[] = [];
      for (const [key, r] of refByKey) {
        if (hidden?.has(key)) continue;
        if (!keyToInstances.get(key)?.some(e => e.mesh.visible)) continue;
        v.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z).project(camera);
        if (v.z < -1 || v.z > 1) continue;
        points.push({ key, x: rect.left + ((v.x + 1) / 2) * rect.width, y: rect.top + ((1 - v.y) / 2) * rect.height });
      }
      return points;
    };
    let marquee: { x: number; y: number; add: boolean; box: HTMLDivElement } | null = null;
    const endMarquee = () => {
      if (!marquee) return;
      marquee.box.remove();
      marquee = null;
      controls.enabled = true;
    };
    const onMarqueeDown = (e: PointerEvent) => {
      if (e.button !== 0 || !e.shiftKey || spaceHeld || transformControls.axis !== null || !onSelectManyRef.current) return;
      controls.enabled = false;
      const box = document.createElement('div');
      box.className = 'cell-marquee';
      box.style.display = 'none';
      document.body.appendChild(box);
      marquee = { x: e.clientX, y: e.clientY, add: e.ctrlKey || e.metaKey, box };
    };
    const onMarqueeMove = (e: PointerEvent) => {
      if (!marquee) return;
      const rect = marqueeRect(marquee.x, marquee.y, e.clientX, e.clientY);
      const show = isMarqueeDrag(marquee.x, marquee.y, e.clientX, e.clientY);
      marquee.box.style.display = show ? 'block' : 'none';
      marquee.box.style.left = `${rect.x0}px`;
      marquee.box.style.top = `${rect.y0}px`;
      marquee.box.style.width = `${rect.x1 - rect.x0}px`;
      marquee.box.style.height = `${rect.y1 - rect.y0}px`;
    };
    const onMarqueeUp = (e: PointerEvent) => {
      const m = marquee;
      if (!m) return;
      endMarquee();
      if (!isMarqueeDrag(m.x, m.y, e.clientX, e.clientY)) return;
      const hits = pointsInRect(refScreenPoints(), marqueeRect(m.x, m.y, e.clientX, e.clientY));
      const next = mergeSelection(selectionKeys(), hits, m.add ? 'add' : 'replace');
      onSelectManyRef.current?.(next, primaryOf(next, hits.length > 0 ? hits[hits.length - 1] : selectedKeyRef.current ?? null));
    };
    mount.addEventListener('pointerdown', onMarqueeDown, true);
    window.addEventListener('pointermove', onMarqueeMove);
    window.addEventListener('pointerup', onMarqueeUp);
    window.addEventListener('pointercancel', endMarquee);

    const ghost = new GhostController(scene, fetchGhostGeometry);
    ghostRef.current = ghost;
    const toScene = (p: { x: number; y: number; z: number }) =>
      new THREE.Vector3(p.x - worldCenter.x, p.y - worldCenter.y, p.z - worldCenter.z);
    const groundPlane = new THREE.Plane(new THREE.Vector3(0, 0, 1), -groundZ);
    const pointAt = (clientX: number, clientY: number) => {
      const rect = renderer.domElement.getBoundingClientRect();
      ndc.x = ((clientX - rect.left) / rect.width) * 2 - 1;
      ndc.y = -((clientY - rect.top) / rect.height) * 2 + 1;
      raycaster.setFromCamera(ndc, camera);
      const hit = raycaster.intersectObjects(pickables.filter(isMeshPickable), false).find(h => h.instanceId != null);
      const local = hit ? hit.point : raycaster.ray.intersectPlane(groundPlane, new THREE.Vector3());
      return local ? { x: local.x + worldCenter.x, y: local.y + worldCenter.y, z: local.z + worldCenter.z } : null;
    };
    const viewCentre = () => ({
      x: controls.target.x + worldCenter.x, y: controls.target.y + worldCenter.y, z: controls.target.z + worldCenter.z,
    });
    const groundAt = (x: number, y: number) => worldGroundAt(raycaster, [...terrainMeshes(scene), ...pickables.filter(isMeshPickable)], worldCenter, x, y);
    const detachPaint = attachPaintStroke({ dom: renderer.domElement, controls, pointAt,
      handler: () => paintRef.current, blocked: () => transformControls.axis !== null });
    let hover: { x: number; y: number } | null = null;
    const trackHover = (e: PointerEvent) => { hover = { x: e.clientX, y: e.clientY }; };
    const clearHover = () => { hover = null; };
    renderer.domElement.addEventListener('pointermove', trackHover);
    renderer.domElement.addEventListener('pointerleave', clearHover);
    const cursorPoint = () => (hover ? pointAt(hover.x, hover.y) : null);
    const detachDrop = attachDropTarget({
      mount,
      ghost,
      pointAt,
      toScene,
      sink: () => ({ placeDrop: onPlaceDropRef.current, log: onDropLogRef.current }),
    });

    const _v = new THREE.Vector3();
    const radiusOf = (r: CellPlacedReference) => {
      const box = (r.modelPath ? modelBBox.get(r.modelPath) : undefined) ?? scolBBox.get(r.formKey);
      const rad = box ? box.getSize(_v).length() * 0.5 * refScale(r.scale) : 60;
      return Math.max(rad, 30);
    };
    const focusOn = (k: string | null) => {
      const r = k ? refByKey.get(k) : undefined;
      if (!r) return;
      const c = new THREE.Vector3(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
      const dist = radiusOf(r) * 3;
      controls.target.copy(c);
      camera.position.set(c.x + dist * 0.8, c.y - dist, c.z + dist * 0.6);
      camera.near = Math.max(dist / 500, 0.05); camera.far = dist * 200;
      camera.updateProjectionMatrix(); controls.update();
    };
    const topDownOn = (k: string | null) => {
      const r = k ? refByKey.get(k) : undefined;
      if (!r) return;
      const c = new THREE.Vector3(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
      const dist = radiusOf(r) * 3;
      controls.target.copy(c);
      camera.position.set(c.x, c.y - 0.001, c.z + dist);
      camera.updateProjectionMatrix(); controls.update();
    };

    const setOrbitTarget = (k: string | null) => {
      const r = k ? refByKey.get(k) : undefined;
      if (r) controls.target.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
      else controls.target.set(0, 0, 0);
      controls.update();
    };
    cameraApiRef.current = { focus: focusOn, topDown: topDownOn, setOrbitTarget, pointAt, viewCentre };
    if (placementApiRef) placementApiRef.current = { pointAt, viewCentre, cursorPoint, groundAt, setPaint: stroke => { paintRef.current = stroke; } };
    setOrbitTarget(selectedKey ?? null);
    orbitKeyRef.current = selectedKey ?? null;
    const savedView = savedViewRef.current;
    if (savedView) {
      camera.position.copy(savedView.position).sub(worldCenter);
      controls.target.copy(savedView.target).sub(worldCenter);
      camera.near = savedView.near;
      camera.far = savedView.far;
      camera.updateProjectionMatrix();
      controls.update();
    }

    const unbindLights = bindCellLightOrbit(controls, lightRig, () => lightSettingsRef.current);
    setLightWire(lightRig, selectedKey ? refByKey.get(selectedKey) ?? null : null);

    const lightRadiiObj = buildLightRadii(lightRefs, worldCenter);
    if (lightRadiiObj) { lightRadiiObj.visible = false; scene.add(lightRadiiObj); }
    let bordersObj: THREE.LineSegments | null = null;
    let waterObj: THREE.Mesh | null = null;
    const collisionOverlay: CollisionOverlay = createCollisionOverlay(
      scene, worldCenter, p => loadCollisionRef.current ? loadCollisionRef.current(p) : Promise.resolve(null));
    const modelRefs = new Map<string, CellPlacedReference[]>();
    for (const g of byModel.values()) {
      const list = modelRefs.get(g.path);
      if (list) list.push(...g.refs); else modelRefs.set(g.path, [...g.refs]);
    }
    collisionOverlay.setModels(modelRefs);
    const heldAxes = new Set<AxisKey>();
    const applyTools = () => {
      const t = toolsRef.current;
      transformControls.setSpace(t.space);
      transformControls.rotationSnap = angleSnapRadians(t.snapAngle, t.angleStep);
      const vis = gizmoModeRef.current === 'scale' ? { x: true, y: true, z: true } : axisVisibility(heldAxes);
      transformControls.showX = vis.x;
      transformControls.showY = vis.y;
      transformControls.showZ = vis.z;
      if (lightRadiiObj) lightRadiiObj.visible = t.lightRadius;
      collisionOverlay.setVisible(t.collision);
      if (bordersObj) bordersObj.visible = t.borders;
      if (waterObj) waterObj.visible = t.water;
      world?.setRange(t.worldRange, t.distantLand);
    };
    applyToolsRef.current = applyTools;
    const applyMode = (mode: GizmoMode) => {
      gizmoModeRef.current = mode;
      transformControls.setMode(mode);
      setGizmoModeState(mode);
      applyTools();
    };
    modeApiRef.current = applyMode;
    const setTool = (key: CellToolFlag, value: boolean) => setToolsRef.current(withToolValue(toolsRef.current, key, value));

    const targetCentroid = (keys: string[]) => {
      const c = new THREE.Vector3();
      for (const k of keys) {
        const r = refByKey.get(k);
        if (r) c.add(new THREE.Vector3(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z));
      }
      return c.divideScalar(Math.max(keys.length, 1));
    };
    const centerOnSelection = () => {
      const keys = selectionKeys();
      if (keys.length === 0) return;
      const delta = targetCentroid(keys).sub(controls.target);
      controls.target.add(delta);
      camera.position.add(delta);
      controls.update();
    };
    const skipChosen = (chosen: Set<string>) => (h: THREE.Intersection) => {
      const owner = (h.object.userData.refs as CellPlacedReference[] | undefined)?.[h.instanceId ?? -1];
      return h.instanceId == null || !owner || chosen.has(owner.formKey);
    };
    const dropSelectionToGround = () => {
      const keys = selectionKeys();
      if (keys.length === 0) return;
      const chosen = new Set(keys);
      const targets = solidMeshes.filter(isMeshPickable);
      const skip = skipChosen(chosen);
      const moved: CellPlacedReference[] = [];
      const pivot = new THREE.Vector3();
      const quat = new THREE.Quaternion();
      for (const k of keys) {
        const r = refByKey.get(k);
        if (!r) continue;
        pivot.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
        const hitZ = dropToGroundZ(pivot, targets, skip, raycaster);
        if (hitZ === null) { onDropLogRef.current?.(`x drop to ground: nothing below ${r.editorId || r.formKey}`); continue; }
        const box = (r.modelPath ? modelBBox.get(r.modelPath) : undefined) ?? scolBBox.get(r.formKey);
        const z = dropPositionZ(hitZ, bottomOffsetOf(box, poseQuaternion(r.rotation, quat), refScale(r.scale))) + worldCenter.z;
        if (Math.abs(z - r.position.z) > 1e-3) moved.push({ ...r, position: { ...r.position, z } });
      }
      commitTransforms(moved);
    };
    const settleSelection = () => {
      const keys = selectionKeys();
      const skip = skipChosen(new Set(keys));
      const targets = solidMeshes.filter(isMeshPickable);
      const probe = new THREE.Vector3();
      const ground = (x: number, y: number, fromZ: number) => dropToGroundZ(probe.set(x, y, fromZ - DROP_LIFT), targets, skip, raycaster);
      commitTransforms(settleAll(keys.map(k => refByKey.get(k)), geometry, worldCenter, ground, onDropLogRef.current));
    };
    const snapSelectionOrientation = () => {
      if (pointerX < 0) return;
      const target = pickRefAt(pointerX, pointerY);
      const keys = selectionKeys();
      if (!target || keys.includes(target.formKey)) return;
      const moved: CellPlacedReference[] = [];
      for (const k of keys) {
        const r = refByKey.get(k);
        if (r && poseKey({ position: r.position, rotation: r.rotation, scale: 0 }) !== poseKey({ position: r.position, rotation: target.rotation, scale: 0 })) {
          moved.push({ ...r, rotation: { ...target.rotation } });
        }
      }
      commitTransforms(moved);
    };
    const runViewAction = (a: CellViewAction) => {
      const t = toolsRef.current;
      if (a.kind === 'mode') applyMode(a.mode);
      else if (a.kind === 'snapGrid') setTool('snapGrid', !t.snapGrid);
      else if (a.kind === 'snapAngle') setTool('snapAngle', !t.snapAngle);
      else if (a.kind === 'borders') setTool('borders', !t.borders);
      else if (a.kind === 'space') setToolsRef.current(withToolValue(t, 'space', t.space === 'local' ? 'world' : 'local'));
      else if (a.kind === 'center') centerOnSelection();
      else if (a.kind === 'dropGround') dropSelectionToGround();
      else if (a.kind === 'settle') settleSelection();
      else snapSelectionOrientation();
    };

    const onKeyDown = (e: KeyboardEvent) => {
      if (!paneActiveRef.current) return;
      const target = e.target as HTMLElement | null;
      const tag = target?.tagName;
      if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT' || target?.isContentEditable) return;
      if (e.key === 'Escape' && ghost.visible) { ghost.hide(); e.preventDefault(); return; }
      const k = e.key.toLowerCase();
      const editKey = cellEditKey(e);
      if (editKey) {
        e.preventDefault();
        if (e.repeat) return;
        if (editKey === 'delete') onDeleteSelectedRef.current?.();
        else onDuplicateSelectedRef.current?.();
        return;
      }
      if (e.key === ' ' && !e.ctrlKey && !e.altKey && !e.metaKey) {
        if (tag === 'BUTTON') return;
        e.preventDefault();
        if (!spaceHeld) { spaceHeld = true; controls.mouseButtons.LEFT = THREE.MOUSE.PAN; }
        return;
      }
      const axis = axisKeyOf(e);
      if (axis) {
        e.preventDefault();
        if (!heldAxes.has(axis)) { heldAxes.add(axis); applyTools(); }
        return;
      }
      const action = cellViewKey(e);
      if (action) {
        e.preventDefault();
        if (!e.repeat) runViewAction(action);
        return;
      }
      const visibility = cellVisibilityKey(e);
      if (visibility === 'unhide') { onUnhideAllRef.current?.(); e.preventDefault(); }
      else if (visibility === 'hide') { onHideSelectedRef.current?.(); e.preventDefault(); }
      else if (k === 'd' && !e.ctrlKey && !e.altKey && !e.shiftKey) { onSelectRef.current?.(null); e.preventDefault(); }
      else if (k === 'f' && e.shiftKey) { focusOn(selectedKeyRef.current ?? null); e.preventDefault(); }
      else if (k === 't' && !e.ctrlKey && !e.altKey && !e.shiftKey) { topDownOn(selectedKeyRef.current ?? null); e.preventDefault(); }
      else if (k === 'm' && !e.ctrlKey && !e.altKey) { onToggleMarkersRef.current?.(); e.preventDefault(); }
      else if (k === 'g' && !e.ctrlKey && !e.altKey) { applyMode('translate'); e.preventDefault(); }
      else if (k === 'r' && !e.ctrlKey && !e.altKey) { applyMode('rotate'); e.preventDefault(); }
    };
    const releaseHeld = () => {
      if (spaceHeld) { spaceHeld = false; controls.mouseButtons.LEFT = THREE.MOUSE.ROTATE; }
      if (heldAxes.size > 0) { heldAxes.clear(); applyTools(); }
    };
    const onKeyUp = (e: KeyboardEvent) => {
      if (e.key === ' ') {
        if (spaceHeld) e.preventDefault();
        spaceHeld = false;
        controls.mouseButtons.LEFT = THREE.MOUSE.ROTATE;
        return;
      }
      const k = e.key.toLowerCase();
      if ((k === 'x' || k === 'y' || k === 'z') && heldAxes.delete(k)) applyTools();
    };
    window.addEventListener('keydown', onKeyDown);
    window.addEventListener('keyup', onKeyUp);
    window.addEventListener('blur', releaseHeld);

    const rebuildCellOverlays = () => {
      disposeOverlay(bordersObj);
      disposeOverlay(waterObj);
      const grid = cellGridRef.current;
      const known = !posBounds.isEmpty();
      bordersObj = buildCellBorders(
        grid?.x, grid?.y, worldCenter, known ? posBounds.min.z - 512 : 0, known ? posBounds.max.z + 512 : 4096);
      waterObj = buildWaterPlane(
        validWaterHeight(waterHeightRef.current),
        waterBounds(grid?.x, grid?.y, known
          ? { minX: posBounds.min.x, minY: posBounds.min.y, maxX: posBounds.max.x, maxY: posBounds.max.y }
          : { minX: 0, minY: 0, maxX: 0, maxY: 0 }),
        worldCenter);
      if (bordersObj) scene.add(bordersObj);
      if (waterObj) scene.add(waterObj);
      applyTools();
    };
    overlaysRebuildRef.current = rebuildCellOverlays;
    rebuildCellOverlays();

    applyCellVisibility(meshEntries, hiddenTypes, lightSettingsRef.current.layers);
    syncHighlights();
    applyHidden(keyToInstances, hiddenRefs, worldCenter);
    attachGizmoTo(selectedKey ?? null);

    const updateBillboards = createBillboardUpdater(billboardGroups, camera, worldCenter);

    const detachScene = onSceneReadyRef.current?.({
      scene, camera, canvas: renderer.domElement, controls, worldCenter, paneActive: () => paneActiveRef.current, focus: focusOn,
    });

    let raf = 0;
    const animate = () => {
      if (cancelled || !paneActiveRef.current) { raf = 0; return; }
      controls.update();
      world?.follow(controls.target);
      updateBillboards(hiddenRefsRef.current);
      if (skyDome.mesh.visible) { skyDome.mesh.position.copy(camera.position); skyDome.mesh.scale.setScalar(camera.far * 0.5); }
      renderer.render(scene, camera);
      raf = requestAnimationFrame(animate);
    };
    setLoopActiveRef.current = active => {
      if (!active) {
        if (raf) { cancelAnimationFrame(raf); raf = 0; }
      } else if (!cancelled && !raf) {
        animate();
      }
    };
    if (paneActiveRef.current) animate();

    const onResize = () => {
      if (!mount) return;
      const w = mount.clientWidth || 600, h = mount.clientHeight || 400;
      camera.aspect = w / h; camera.updateProjectionMatrix(); renderer.setSize(w, h);
    };
    const ro = new ResizeObserver(onResize);
    ro.observe(mount);

    return () => {
      cancelled = true;
      setLoopActiveRef.current = () => {};
      cancelAnimationFrame(raf);
      ro.disconnect();
      renderer.domElement.removeEventListener('pointerdown', onPointerDown);
      renderer.domElement.removeEventListener('pointerup', onPointerUp);
      renderer.domElement.removeEventListener('dblclick', onRefDblClick);
      renderer.domElement.removeEventListener('pointermove', onPointerMove);
      renderer.domElement.removeEventListener('pointermove', trackHover);
      renderer.domElement.removeEventListener('pointerleave', clearHover);
      mount.removeEventListener('pointerdown', onMarqueeDown, true);
      window.removeEventListener('pointermove', onMarqueeMove);
      window.removeEventListener('pointerup', onMarqueeUp);
      window.removeEventListener('pointercancel', endMarquee);
      endMarquee();
      window.removeEventListener('keydown', onKeyDown);
      window.removeEventListener('keyup', onKeyUp);
      window.removeEventListener('blur', releaseHeld);
      disposeOverlay(lightRadiiObj);
      disposeOverlay(bordersObj);
      disposeOverlay(waterObj);
      collisionOverlay.dispose();
      modeApiRef.current = () => {};
      applyToolsRef.current = () => {};
      selectionSyncRef.current = () => {};
      overlaysRebuildRef.current = () => {};
      detachScene?.();
      unbindLights();
      lightRigRef.current = null;
      skyDomeRef.current = null;
      savedViewRef.current = {
        position: camera.position.clone().add(worldCenterRef.current),
        target: controls.target.clone().add(worldCenterRef.current),
        near: camera.near,
        far: camera.far,
      };
      transformControls.dispose();
      controls.dispose();
      disposables.forEach(d => d.dispose());
      world?.dispose();
      textures.release();
      disposeSceneObjects(scene, new Set(geometryCache.values()));
      renderer.renderLists.dispose();
      if (renderer.domElement.parentElement === mount) mount.removeChild(renderer.domElement);
      meshEntriesRef.current = [];
      highlightRef.current = null;
      gizmoAttachRef.current = null;
      detachDrop();
      detachPaint();
      ghost.dispose();
      ghostRef.current = null;
      if (placementApiRef) placementApiRef.current = null;
      scolBBoxRef.current = new Map();
    };
  }, [references, geometry, loadTexture, lighting, worldspace, loadTerrain, loadNeighbours]);

  useEffect(() => {
    applyCellVisibility(meshEntriesRef.current, hiddenTypes, lightSettings.layers);
  }, [hiddenTypes, lightSettings.layers]);

  useEffect(() => {
    selectionSyncRef.current();
    gizmoAttachRef.current?.(selectedKey ?? null);
    if (orbitKeyRef.current !== (selectedKey ?? null)) {
      orbitKeyRef.current = selectedKey ?? null;
      cameraApiRef.current?.setOrbitTarget(selectedKey ?? null);
    }
    if (lightRigRef.current)
      setLightWire(lightRigRef.current, selectedKey ? refByKeyRef.current.get(selectedKey) ?? null : null);
  }, [selectedKey, selectedKeys]);

  useEffect(() => {
    applyToolsRef.current();
  }, [tools]);

  useEffect(() => {
    overlaysRebuildRef.current();
  }, [cellGrid?.x, cellGrid?.y, waterHeight]);

  useEffect(() => {
    lightSettingsRef.current = lightSettings;
    const rig = lightRigRef.current;
    if (rig) applySkyFrame(rig, skyDomeRef.current, skyData, lightSettings, sceneRadiusRef.current);
    if (rendererRef.current) setCellExposure(rendererRef.current, lightSettings);
  }, [lightSettings, skyData, references, geometry, loadTexture, lighting]);

  useEffect(() => {
    applyHidden(keyToInstancesRef.current, hiddenRefs, worldCenterRef.current);
  }, [hiddenRefs]);

  useEffect(() => {
    const ghost = ghostRef.current;
    if (!ghost) return;
    const c = previewItem ? cameraApiRef.current?.viewCentre() : null;
    if (!previewItem || !c) { ghost.hide(); return; }
    const wc = worldCenterRef.current;
    ghost.show(previewItem.modelPath, new THREE.Vector3(c.x - wc.x, c.y - wc.y, c.z - wc.z));
  }, [previewItem]);

  return (
    <>
      <div ref={mountRef} className="nif-viewport cell-viewport" />
      <CellViewportToolbar
        mode={gizmoMode}
        onMode={mode => modeApiRef.current(mode)}
        tools={tools}
        onTools={setTools}
        selectionCount={selectedKeys?.size ?? (selectedKey ? 1 : 0)}
        exterior={Boolean(worldspace)}
      />
    </>
  );
}
