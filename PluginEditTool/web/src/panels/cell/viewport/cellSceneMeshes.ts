import * as THREE from 'three';
import type { NifGeo } from '../../nif/nifGeo';
import { modelPartsOf, type CellGeoMap } from './cellGeometry';
import type { CellPlacedReference } from '../../../core/backend';
import type { ToggleableLayer } from './cellLighting';
import { makeCellEffectMaterial, shapeMapPaths, shapeMaterialPlan, shapeTextureTiling } from './cellTextureLoad';
import { buildPlaceholderGroups, buildSplineMeshes, type PlaceholderItem } from './cellPlaceholders';
import { placeholderKindOf } from './cellPlaceholderKind';
import { billboardMatrix, shapeWorldMatrix, vertsCentroid } from '../../../util/billboard';
import {
  cellLayerKindOf, cellLayerOf, FX_LAYER, hasRenderableShapes, MARKER_LAYER, toggleLayerOf,
} from '../../../util/cellLayer';
import { refRotation, refScale, type InstanceRef } from '../../../util/cellInstances';
import type { CellTextureBinding } from './cellTextureHost';

export type NifShape = NifGeo['shapes'][number];
export type MeshEntry = { mesh: THREE.Object3D; recordType: string; layer?: ToggleableLayer };
export type ModelGroup = { path: string; recordType: string; layer?: ToggleableLayer; refs: CellPlacedReference[] };
type ScolPlacement = { x: number; y: number; z: number; rx: number; ry: number; rz: number; scale: number };
type ScolEntry = { parent: CellPlacedReference; placement: ScolPlacement };

export type CellReferenceGroups = {
  posBounds: THREE.Box3;
  byModel: Map<string, ModelGroup>;
  byDecal: Map<string, CellPlacedReference[]>;
  byScolModel: Map<string, ScolEntry[]>;
  placeholders: PlaceholderItem[];
  splines: CellPlacedReference[];
};

export function groupCellReferences(references: CellPlacedReference[], geometry: CellGeoMap): CellReferenceGroups {
  const groups: CellReferenceGroups = {
    posBounds: new THREE.Box3(), byModel: new Map(), byDecal: new Map(), byScolModel: new Map(), placeholders: [], splines: [],
  };
  const { posBounds, byModel, byDecal, byScolModel, placeholders, splines } = groups;
  const goodGeo = (path: string | null | undefined) => hasRenderableShapes(path ? geometry[path] : undefined);
  for (const r of references) {
    posBounds.expandByPoint(new THREE.Vector3(r.position.x, r.position.y, r.position.z));
    if (r.spline) {
      splines.push(r);
      continue;
    }
    if (r.decalDiffuse) {
      const list = byDecal.get(r.decalDiffuse);
      if (list) list.push(r); else byDecal.set(r.decalDiffuse, [r]);
      continue;
    }
    const kind = cellLayerKindOf(r);
    const path = r.modelPath;
    const resolved = !!path && goodGeo(path);
    const placeholderKind = placeholderKindOf(r, kind, resolved);
    if (placeholderKind) {
      placeholders.push({ ref: r, kind: placeholderKind, recordType: cellLayerOf(r, path ? geometry[path] : undefined) });
      continue;
    }
    if (path && resolved) {
      const layer = toggleLayerOf(kind);
      const recordType = cellLayerOf(r, geometry[path]);
      const key = `${layer ?? ''}|${recordType}|${path}`;
      const group = byModel.get(key);
      if (group) group.refs.push(r); else byModel.set(key, { path, recordType, layer, refs: [r] });
      continue;
    }
    let anyPartOk = false;
    for (const part of modelPartsOf(r)) {
      if (!goodGeo(part.modelPath)) continue;
      anyPartOk = true;
      const list = byScolModel.get(part.modelPath);
      const entries = part.placements.map(placement => ({ parent: r, placement }));
      if (list) list.push(...entries); else byScolModel.set(part.modelPath, entries);
    }
    if (!anyPartOk && !(kind === 'light' && r.light)) {
      placeholders.push({
        ref: r,
        kind: kind === 'effect' ? 'effect' : 'unresolved',
        recordType: cellLayerOf(r, r.modelPath ? geometry[r.modelPath] : undefined),
      });
    }
  }
  return groups;
}

export type BillboardGroup = {
  inst: THREE.InstancedMesh; refs: CellPlacedReference[]; centroid: THREE.Vector3; local?: THREE.Matrix4; mode?: number;
};

export type CellMeshBuild = {
  pickables: THREE.InstancedMesh[];
  solidMeshes: THREE.InstancedMesh[];
  meshEntries: MeshEntry[];
  modelBBox: Map<string, THREE.Box3>;
  scolBBox: Map<string, THREE.Box3>;
  keyToInstances: Map<string, InstanceRef[]>;
  billboardGroups: BillboardGroup[];
  disposables: { dispose: () => void }[];
  addInstance: (inst: THREE.InstancedMesh, id: number, r: CellPlacedReference, billboard: boolean, local?: THREE.Matrix4) => void;
};

export function buildCellMeshes(
  scene: THREE.Object3D,
  groups: CellReferenceGroups,
  geometry: CellGeoMap,
  worldCenter: THREE.Vector3,
  geometryCache: Map<NifShape, THREE.BufferGeometry>,
  textures: CellTextureBinding | null,
): CellMeshBuild {
  const keyToInstances = new Map<string, InstanceRef[]>();
  const build: CellMeshBuild = {
    pickables: [], solidMeshes: [], meshEntries: [], modelBBox: new Map(), scolBBox: new Map(), keyToInstances,
    billboardGroups: [], disposables: [],
    addInstance: (inst, id, r, billboard, local) => {
      const entry: InstanceRef = { mesh: inst, id, ref: r, billboard, local };
      const arr = keyToInstances.get(r.formKey);
      if (arr) arr.push(entry); else keyToInstances.set(r.formKey, [entry]);
    },
  };
  const { pickables, solidMeshes, meshEntries, modelBBox, scolBBox, billboardGroups, disposables, addInstance } = build;
  const dummy = new THREE.Object3D();
  const boundsCorner = new THREE.Vector3();
  const usedShapes = new Set<NifShape>();

  const shapeGeometry = (shape: NifShape) => {
    usedShapes.add(shape);
    const cached = geometryCache.get(shape);
    if (cached) return cached;
    const g = new THREE.BufferGeometry();
    g.setAttribute('position', new THREE.Float32BufferAttribute(shape.verts, 3));
    if (shape.uvs.length > 0) g.setAttribute('uv', new THREE.Float32BufferAttribute(shape.uvs, 2));
    g.setIndex(shape.tris);
    if (shape.normals.length === shape.verts.length)
      g.setAttribute('normal', new THREE.Float32BufferAttribute(shape.normals, 3));
    else
      g.computeVertexNormals();
    if (shape.vertexColors?.length) g.setAttribute('color', new THREE.Float32BufferAttribute(shape.vertexColors, 4));
    g.computeBoundingBox();
    geometryCache.set(shape, g);
    return g;
  };

  const buildShapeMesh = (shape: NifShape, modelPath: string) => {
    const g = shapeGeometry(shape);
    const hasUV = shape.uvs.length > 0;
    const maps = shapeMapPaths(shape);
    const tiling = shapeTextureTiling(shape);
    const plan = shapeMaterialPlan(shape, hasUV && !!maps.smoothSpec);
    const mat = shape.effectShader
      ? makeCellEffectMaterial(shape.effect)
      : new THREE.MeshStandardMaterial({
        color: 0x9aa0aa,
        metalness: plan.metalness,
        roughness: plan.roughness,
        side: plan.side === 'double' ? THREE.DoubleSide : THREE.FrontSide,
        alphaTest: plan.alphaTest ?? 0,
        transparent: plan.transparent,
        opacity: plan.opacity,
        emissive: plan.emissive ? new THREE.Color().setRGB(...plan.emissive, THREE.SRGBColorSpace) : 0x000000,
        emissiveIntensity: plan.emissiveIntensity,
      });
    if (g.getAttribute('color')) mat.vertexColors = true;
    disposables.push(mat);
    textures?.noteShape(shape, !!maps.diffuse);
    if (hasUV && textures) {
      const std = mat as THREE.MeshStandardMaterial;
      if (maps.diffuse) textures.requestMap(std, 'map', modelPath, maps.diffuse, 'plain', tiling);
      if (maps.normal && !shape.effectShader) textures.requestMap(std, 'normalMap', modelPath, maps.normal, 'normal', tiling);
      if (maps.smoothSpec && !shape.effectShader) textures.requestMap(std, 'roughnessMap', modelPath, maps.smoothSpec, 'gloss', tiling);
      if (maps.glow && !shape.effectShader) textures.requestMap(std, 'emissiveMap', modelPath, maps.glow, 'plain', tiling);
    }
    return { geometry: g, material: mat };
  };

  const addMesh = (inst: THREE.InstancedMesh, refs: CellPlacedReference[], entry: MeshEntry, solid: boolean) => {
    inst.instanceMatrix.needsUpdate = true;
    inst.frustumCulled = false;
    inst.userData.refs = refs;
    scene.add(inst);
    pickables.push(inst);
    meshEntries.push(entry);
    if (solid) solidMeshes.push(inst);
  };

  for (const { path: modelPath, recordType, layer, refs } of groups.byModel.values()) {
    const nifGeo = geometry[modelPath] as NifGeo;
    const modelBox = new THREE.Box3();
    for (const shape of nifGeo.shapes) {
      if (!shape.verts.length || !shape.tris.length) continue;
      const { geometry: g, material: mat } = buildShapeMesh(shape, modelPath);
      if (shape.billboard && shape.world?.length === 16) {
        const wm = shapeWorldMatrix(shape.world);
        for (let i = 0; i < shape.verts.length; i += 3) {
          boundsCorner.set(shape.verts[i], shape.verts[i + 1], shape.verts[i + 2]).applyMatrix4(wm);
          modelBox.expandByPoint(boundsCorner);
        }
      } else if (g.boundingBox) {
        modelBox.union(g.boundingBox);
      }
      const inst = new THREE.InstancedMesh(g, mat, refs.length);
      refs.forEach((r, i) => {
        dummy.position.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
        refRotation(r.rotation.x, r.rotation.y, r.rotation.z, dummy.rotation);
        dummy.scale.setScalar(refScale(r.scale));
        dummy.updateMatrix();
        inst.setMatrixAt(i, dummy.matrix);
      });
      addMesh(inst, refs, { mesh: inst, recordType, layer }, !layer && recordType !== MARKER_LAYER && recordType !== FX_LAYER);
      if (!shape.billboard) cullOffscreen(inst);
      const shapeWorld = shape.world?.length === 16 ? shapeWorldMatrix(shape.world) : undefined;
      refs.forEach((r, i) => addInstance(inst, i, r, !!shape.billboard, shapeWorld));
      if (shape.billboard) {
        billboardGroups.push({ inst, refs, centroid: vertsCentroid(shape.verts), local: shapeWorld, mode: shape.billboardMode });
      }
    }
    if (!modelBox.isEmpty()) modelBBox.set(modelPath, modelBox);
  }

  const refPos = new THREE.Vector3();
  const refQuat = new THREE.Quaternion();
  const refScaleV = new THREE.Vector3();
  const refM = new THREE.Matrix4();
  const locPos = new THREE.Vector3();
  const locQuat = new THREE.Quaternion();
  const locScale = new THREE.Vector3();
  for (const [modelPath, entries] of groups.byScolModel) {
    const nifGeo = geometry[modelPath] as NifGeo;
    for (const shape of nifGeo.shapes) {
      if (!shape.verts.length || !shape.tris.length) continue;
      const { geometry: g, material: mat } = buildShapeMesh(shape, modelPath);
      const inst = new THREE.InstancedMesh(g, mat, entries.length);
      const locals: THREE.Matrix4[] = [];
      entries.forEach(({ parent, placement }, i) => {
        refPos.set(parent.position.x - worldCenter.x, parent.position.y - worldCenter.y, parent.position.z - worldCenter.z);
        refQuat.setFromEuler(refRotation(parent.rotation.x, parent.rotation.y, parent.rotation.z));
        refScaleV.setScalar(refScale(parent.scale));
        refM.compose(refPos, refQuat, refScaleV);
        locPos.set(placement.x, placement.y, placement.z);
        locQuat.setFromEuler(refRotation(placement.rx, placement.ry, placement.rz));
        locScale.setScalar(placement.scale || 1);
        const local = new THREE.Matrix4().compose(locPos, locQuat, locScale);
        locals.push(local);
        dummy.matrix.multiplyMatrices(refM, local);
        inst.setMatrixAt(i, dummy.matrix);
        if (g.boundingBox) {
          const box = g.boundingBox.clone().applyMatrix4(local);
          const existing = scolBBox.get(parent.formKey);
          if (existing) existing.union(box); else scolBBox.set(parent.formKey, box);
        }
      });
      const parents = entries.map(e => e.parent);
      addMesh(inst, parents, { mesh: inst, recordType: cellLayerOf(entries[0].parent, nifGeo) }, true);
      cullOffscreen(inst);
      entries.forEach(({ parent }, i) => addInstance(inst, i, parent, false, locals[i]));
    }
  }

  const decalGeo = new THREE.PlaneGeometry(1, 1);
  disposables.push(decalGeo);
  for (const [texPath, refs] of groups.byDecal) {
    const mat = new THREE.MeshBasicMaterial({
      color: 0xffffff, side: THREE.DoubleSide, transparent: true, depthWrite: false, visible: false,
    });
    disposables.push(mat);
    textures?.requestDecal(mat, texPath);
    const inst = new THREE.InstancedMesh(decalGeo, mat, refs.length);
    refs.forEach((r, i) => {
      dummy.position.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
      refRotation(r.rotation.x, r.rotation.y, r.rotation.z, dummy.rotation);
      dummy.scale.set((r.decalWidth || 32) * refScale(r.scale), (r.decalHeight || 32) * refScale(r.scale), 1);
      dummy.updateMatrix();
      inst.setMatrixAt(i, dummy.matrix);
    });
    inst.instanceMatrix.needsUpdate = true;
    inst.userData.refs = refs;
    scene.add(inst);
    pickables.push(inst);
    meshEntries.push({ mesh: inst, recordType: cellLayerOf(refs[0], undefined) });
    refs.forEach((r, i) => addInstance(inst, i, r, false));
  }

  const placeholderBuild = buildPlaceholderGroups(groups.placeholders, worldCenter, geometry);
  disposables.push(...placeholderBuild.disposables);
  for (const group of placeholderBuild.groups) {
    scene.add(group.mesh);
    if (group.pickable) pickables.push(group.mesh);
    meshEntries.push({ mesh: group.mesh, recordType: group.recordType, layer: group.layer });
    group.refs.forEach((r, i) => addInstance(group.mesh, i, r, false, group.locals[i]));
  }

  for (const { mesh, ref } of buildSplineMeshes(groups.splines, worldCenter, disposables)) {
    addMesh(mesh, [ref], { mesh, recordType: cellLayerOf(ref, undefined) }, true);
    addInstance(mesh, 0, ref, false);
  }

  for (const [shape, g] of geometryCache) {
    if (usedShapes.has(shape)) continue;
    geometryCache.delete(shape);
    g.dispose();
  }
  return build;
}

// Billboards and splines stay unculled: their instance matrices change without a bounding-sphere update.
export function cullOffscreen(inst: THREE.InstancedMesh): void {
  inst.computeBoundingSphere();
  inst.frustumCulled = true;
}

const grownSphere = new THREE.Sphere();
const grownMatrix = new THREE.Matrix4();

export function growCullingSphere(inst: THREE.InstancedMesh, instanceId: number): void {
  if (!inst.frustumCulled || !inst.boundingSphere) return;
  if (!inst.geometry.boundingSphere) inst.geometry.computeBoundingSphere();
  const shape = inst.geometry.boundingSphere;
  if (!shape) return;
  inst.getMatrixAt(instanceId, grownMatrix);
  inst.boundingSphere.union(grownSphere.copy(shape).applyMatrix4(grownMatrix));
}

export function createBillboardUpdater(
  groups: BillboardGroup[], camera: THREE.Camera, worldCenter: THREE.Vector3,
): (hidden: ReadonlySet<string> | undefined) => void {
  const base = new THREE.Matrix4();
  const out = new THREE.Matrix4();
  const quat = new THREE.Quaternion();
  const pos = new THREE.Vector3();
  const scale = new THREE.Vector3();
  const zero = new THREE.Matrix4().makeScale(0, 0, 0);
  const euler = new THREE.Euler();
  const lastCamera = new THREE.Matrix4().makeScale(0, 0, 0);
  let lastHidden: ReadonlySet<string> | undefined;
  let lastVisible = -1;
  return hidden => {
    if (groups.length === 0) return;
    const visible = groups.reduce((n, grp) => n + (grp.inst.visible ? 1 : 0), 0);
    camera.updateMatrixWorld();
    if (hidden === lastHidden && visible === lastVisible && camera.matrixWorld.equals(lastCamera)) return;
    lastHidden = hidden;
    lastVisible = visible;
    lastCamera.copy(camera.matrixWorld);
    for (const grp of groups) {
      if (!grp.inst.visible) continue;
      grp.refs.forEach((r, i) => {
        if (hidden?.has(r.formKey)) { grp.inst.setMatrixAt(i, zero); return; }
        pos.set(r.position.x - worldCenter.x, r.position.y - worldCenter.y, r.position.z - worldCenter.z);
        quat.setFromEuler(refRotation(r.rotation.x, r.rotation.y, r.rotation.z, euler));
        scale.setScalar(refScale(r.scale));
        base.compose(pos, quat, scale);
        if (grp.local) base.multiply(grp.local);
        billboardMatrix(out, base, grp.centroid, camera, grp.mode);
        grp.inst.setMatrixAt(i, out);
      });
      grp.inst.instanceMatrix.needsUpdate = true;
    }
  };
}

export function disposeSceneObjects(scene: THREE.Object3D, keep: ReadonlySet<THREE.BufferGeometry>): void {
  scene.traverse(obj => {
    if (obj instanceof THREE.InstancedMesh) obj.dispose();
    const drawable = obj as THREE.Object3D & Partial<Pick<THREE.Mesh, 'geometry' | 'material'>>;
    if (drawable.geometry && !keep.has(drawable.geometry)) drawable.geometry.dispose();
    const material = drawable.material;
    if (Array.isArray(material)) material.forEach(m => m.dispose());
    else material?.dispose();
  });
}
