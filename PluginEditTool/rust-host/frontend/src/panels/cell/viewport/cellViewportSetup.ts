import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { createSelectionHighlight } from './cellViewportHighlights';
import {
  bindCellTextures, buildCellLightRig, buildCellMeshes, buildLightMarkers, buildSkyDome, cellLightBase,
  configureCellRenderer, createTexHost, fo4LightToThree, groupCellReferences,
  type CellPlacedReference, type PointLightPlan,
} from './cellViewportScene';
import type { CellViewportProps, CellWorld } from './cellViewportTypes';
import type { ViewportRefs } from './useCellViewportRefs';

const VIEW_COLOURS = { background: 0x17181c, gridCentre: 0x3a5a80, gridLines: 0x2a2a30 } as const;

function createRenderer(): THREE.WebGLRenderer | null {
  try {
    return new THREE.WebGLRenderer({ antialias: true });
  } catch {
    return null;
  }
}

export function createCellStage(mount: HTMLDivElement, { rendererRef, lightSettingsRef }: ViewportRefs) {
  const width = mount.clientWidth || 600;
  const height = mount.clientHeight || 400;

  const scene = new THREE.Scene();
  scene.background = new THREE.Color(VIEW_COLOURS.background);

  const camera = new THREE.PerspectiveCamera(55, width / height, 0.1, 5_000_000);
  camera.up.set(0, 0, 1);

  const renderer = rendererRef.current ?? createRenderer();
  if (!renderer) return null;
  renderer.setSize(width, height);
  renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
  configureCellRenderer(renderer, lightSettingsRef.current);
  rendererRef.current = renderer;
  mount.appendChild(renderer.domElement);

  const controls = new OrbitControls(camera, renderer.domElement);
  controls.enableDamping = true;
  controls.dampingFactor = 0.08;
  return { mount, scene, camera, renderer, controls };
}

export type CellStage = NonNullable<ReturnType<typeof createCellStage>>;

function planSceneLights(references: CellPlacedReference[], worldCenter: THREE.Vector3): PointLightPlan[] {
  const sceneLights: PointLightPlan[] = [];
  for (const r of references) {
    if (!r.light) continue;
    const plan = fo4LightToThree(r.light, [
      r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z,
    ]);
    if (plan?.visible) sceneLights.push(plan);
  }
  return sceneLights;
}

export function buildCellContent(
  { scene, camera }: CellStage, props: CellViewportProps, refs: ViewportRefs, world: CellWorld, isCancelled: () => boolean,
) {
  const { references, geometry, loadTexture, onTextureStats, lighting } = props;
  const refByKey = new Map<string, CellPlacedReference>();
  for (const r of references) refByKey.set(r.formKey, r);
  const groups = groupCellReferences(references, geometry);
  const { posBounds, byModel } = groups;
  const worldCenter = posBounds.getCenter(new THREE.Vector3());
  refs.worldCenterRef.current.copy(worldCenter);
  const sceneLights = planSceneLights(references, worldCenter);

  const host = refs.texHostRef.current ??= createTexHost();
  const textures = bindCellTextures(host, loadTexture, onTextureStats, isCancelled);
  const geometryCache = refs.geometryCacheRef.current;
  const build = buildCellMeshes(scene, groups, geometry, worldCenter, geometryCache, loadTexture ? textures : null);
  const { pickables, meshEntries, keyToInstances, disposables, addInstance } = build;
  const detachWorld = world.attach(scene, worldCenter, camera, textures);
  const highlight = createSelectionHighlight(scene, disposables);

  refs.meshEntriesRef.current = meshEntries;
  refs.refByKeyRef.current = refByKey;
  refs.keyToInstancesRef.current = keyToInstances;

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
  refs.lightRigRef.current = lightRig;
  disposables.push(lightRig);
  const skyDome = buildSkyDome(scene);
  refs.skyDomeRef.current = skyDome;
  refs.sceneRadiusRef.current = radius;
  disposables.push(skyDome);

  const groundZ = posBounds.isEmpty() ? 0 : posBounds.min.z - worldCenter.z;
  if (!props.worldspace) {
    const grid = new THREE.GridHelper(radius * 2.5, 24, VIEW_COLOURS.gridCentre, VIEW_COLOURS.gridLines);
    grid.rotation.x = Math.PI / 2;
    grid.position.set(0, 0, groundZ);
    scene.add(grid);
  }
  const axes = new THREE.AxesHelper(radius * 0.5);
  scene.add(axes);

  return {
    ...build, refByKey, posBounds, byModel, worldCenter, highlight, lightRefs, lightRig, skyDome, radius, groundZ,
    textures, geometryCache, detachWorld,
  };
}

export type CellContent = ReturnType<typeof buildCellContent>;
