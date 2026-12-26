import * as THREE from 'three';
import type { HkxBone } from '../../core/backend';
import type { NifShapeGeo } from '../nif/nifGeo';
import { applyShapeTextures, plainShapeMaterial, type ShapeMat } from '../../util/shapeTextures';
import { makeEffectMaterial } from '../../util/effectMaterial';
import { poseShape } from '../../util/skinPose';
import { meshDrawState, type MeshMode } from '../../util/hkxViewOptions';

export interface HkxBody {
  shapes: NifShapeGeo[];
  loadTexture?: (relPath: string, reconstructZ?: boolean) => Promise<string>;
}

interface BodyMesh {
  shape: NifShapeGeo;
  geometry: THREE.BufferGeometry;
  solid: THREE.Mesh;
  wire: THREE.Mesh;
}

function buildBodyMesh(shape: NifShapeGeo, wireMaterial: THREE.Material) {
  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute('position', new THREE.Float32BufferAttribute(shape.verts, 3));
  const hasUV = shape.uvs.length > 0;
  if (hasUV) geometry.setAttribute('uv', new THREE.Float32BufferAttribute(shape.uvs, 2));
  geometry.setAttribute('normal', new THREE.Float32BufferAttribute(
    shape.normals.length === shape.verts.length ? shape.normals : new Array<number>(shape.verts.length).fill(0), 3));
  geometry.setIndex(shape.tris);
  if (shape.normals.length !== shape.verts.length) geometry.computeVertexNormals();
  const mat: ShapeMat = shape.effectShader ? makeEffectMaterial(shape.effect, true) : plainShapeMaterial(false);
  mat.polygonOffset = true;
  mat.polygonOffsetFactor = 1;
  mat.polygonOffsetUnits = 1;
  const solid = new THREE.Mesh(geometry, mat);
  const wire = new THREE.Mesh(geometry, wireMaterial);
  return { mesh: { shape, geometry, solid, wire }, target: { mat, shape, hasUV } };
}

function poseMesh(shape: NifShapeGeo, geometry: THREE.BufferGeometry, bones: HkxBone[] | null): number {
  if (!shape.skin) return 0;
  const posed = bones ? poseShape(shape.verts, shape.normals, shape.skin, bones) : null;
  const position = geometry.getAttribute('position') as THREE.BufferAttribute;
  position.array.set(posed ? posed.positions : shape.verts);
  position.needsUpdate = true;
  const normal = geometry.getAttribute('normal') as THREE.BufferAttribute;
  const restored = posed && posed.normals.length === position.array.length ? posed.normals
    : shape.normals.length === shape.verts.length ? shape.normals : null;
  if (restored) {
    normal.array.set(restored);
    normal.needsUpdate = true;
  } else if (!posed) {
    geometry.computeVertexNormals();
  }
  geometry.computeBoundingSphere();
  return posed ? posed.unmatched : 0;
}

export function createBodyLayer(scene: THREE.Scene) {
  const wireMaterial = new THREE.MeshBasicMaterial({ color: 0xcfe8ff, wireframe: true, transparent: true, opacity: 0.6 });
  let group: THREE.Group | null = null;
  let meshes: BodyMesh[] = [];
  let materials: ShapeMat[] = [];
  const textures: THREE.Texture[] = [];
  let generation = 0;
  let meshState = { solid: true, wire: false };

  const clear = () => {
    generation++;
    if (group) scene.remove(group);
    for (const mesh of meshes) mesh.geometry.dispose();
    for (const mat of materials) mat.dispose();
    for (const tex of textures) tex.dispose();
    materials = [];
    textures.length = 0;
    meshes = [];
    group = null;
  };

  const applyMesh = () => {
    for (const mesh of meshes) {
      mesh.solid.visible = meshState.solid;
      mesh.wire.visible = meshState.wire;
    }
  };

  return {
    group: () => group,
    set(body: HkxBody | null): THREE.Group | null {
      clear();
      if (!body) return null;
      const built = generation;
      const next = new THREE.Group();
      const targets: ReturnType<typeof buildBodyMesh>['target'][] = [];
      for (const shape of body.shapes) {
        if (!shape.verts.length || !shape.tris.length) continue;
        const { mesh, target } = buildBodyMesh(shape, wireMaterial);
        next.add(mesh.solid, mesh.wire);
        meshes.push(mesh);
        materials.push(target.mat);
        targets.push(target);
      }
      group = next;
      applyMesh();
      scene.add(next);
      if (body.loadTexture) applyShapeTextures(targets, body.loadTexture, () => built !== generation, textures);
      return next;
    },
    pose(bones: HkxBone[] | null): number {
      let unmatched = 0;
      for (const { shape, geometry } of meshes) unmatched = Math.max(unmatched, poseMesh(shape, geometry, bones));
      return unmatched;
    },
    setMesh(mode: MeshMode, wireframe: boolean) {
      meshState = meshDrawState(mode, wireframe);
      applyMesh();
    },
    dispose() {
      clear();
      wireMaterial.dispose();
    },
  };
}
