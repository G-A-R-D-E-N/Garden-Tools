import { useEffect, useRef } from 'react';
import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { useIsPaneActive } from '../../shell/workbenchContext';
import { applyShapeTextures } from '../../util/shapeTextures';
import { poseShape } from '../../util/skinPose';
import type { NifShapeGeo } from '../nif/nifGeo';
import type { PlacedShape, WeaponReport } from './weaponModel';

export type TextureLoad = (relPath: string, reconstructZ?: boolean) => Promise<string>;

export interface WeaponViewportProps {
  loadWeapon: TextureLoad | null;
  loadAttachment: TextureLoad | null;
  loadBody: TextureLoad | null;
  weapon: NifShapeGeo[] | null;
  attachment: NifShapeGeo[] | null;
  body: NifShapeGeo[] | null;
  report: WeaponReport | null;
  sightView: boolean;
  fov: number;
}

const COLOURS = { weapon: 0x8a8f98, attachment: 0xd99a3c, body: 0x6f8fb0 };

interface Stage {
  scene: THREE.Scene;
  camera: THREE.PerspectiveCamera;
  controls: OrbitControls;
  weapon: THREE.Group;
  attachment: THREE.Group;
  body: THREE.Group;
  framed: boolean;
}

function fill(group: THREE.Group, shapes: NifShapeGeo[] | null, colour: number, textured = false) {
  for (const child of [...group.children] as THREE.Mesh[]) {
    child.geometry.dispose();
    (child.material as THREE.Material).dispose();
    group.remove(child);
  }
  for (const shape of shapes ?? []) {
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute('position', new THREE.Float32BufferAttribute(shape.verts.slice(), 3));
    geometry.setIndex(shape.tris.slice());
    const hasUV = textured && shape.uvs?.length === (shape.verts.length / 3) * 2;
    if (hasUV) geometry.setAttribute('uv', new THREE.Float32BufferAttribute(shape.uvs, 2));
    geometry.computeVertexNormals();
    const material = new THREE.MeshStandardMaterial({ color: colour, side: THREE.DoubleSide, flatShading: !hasUV });
    const mesh = new THREE.Mesh(geometry, material);
    mesh.userData.shape = shape;
    mesh.userData.hasUV = hasUV;
    mesh.matrixAutoUpdate = false;
    mesh.frustumCulled = false;
    group.add(mesh);
  }
}

function show(group: THREE.Group, shapes: NifShapeGeo[] | null, colour: number, load: TextureLoad | null) {
  fill(group, shapes, colour, !!load);
  if (!load) return undefined;
  let cancelled = false;
  const textures: THREE.Texture[] = [];
  const targets = (group.children as THREE.Mesh[]).map(mesh => ({
    mat: mesh.material as THREE.MeshStandardMaterial,
    shape: mesh.userData.shape as NifShapeGeo,
    hasUV: mesh.userData.hasUV as boolean,
  }));
  applyShapeTextures(targets, load, () => cancelled, textures);
  return () => {
    cancelled = true;
    for (const texture of textures) texture.dispose();
  };
}

function setVertices(mesh: THREE.Mesh, vertices: number[]) {
  const position = mesh.geometry.getAttribute('position') as THREE.BufferAttribute;
  position.copyArray(vertices);
  position.needsUpdate = true;
  mesh.geometry.computeVertexNormals();
  mesh.geometry.boundingBox = null;
}

function place(group: THREE.Group, placed: PlacedShape[] | undefined) {
  const byBlock = new Map((placed ?? []).map(p => [p.block, p]));
  for (const mesh of group.children as THREE.Mesh[]) {
    const shape = mesh.userData.shape as NifShapeGeo;
    const entry = byBlock.get(shape.block ?? -1);
    mesh.visible = !!entry;
    if (!entry) continue;
    const posed = entry.positions?.length === shape.verts.length ? entry.positions : undefined;
    if (posed || mesh.userData.posed) setVertices(mesh, posed ?? shape.verts);
    mesh.userData.posed = !!posed;
    const m = entry.matrix;
    mesh.matrix.set(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], 0, 0, 0, 1);
    mesh.matrixWorldNeedsUpdate = true;
  }
}

function poseBody(group: THREE.Group, report: WeaponReport | null) {
  const pose = report?.rig?.pose;
  for (const mesh of group.children as THREE.Mesh[]) {
    const shape = mesh.userData.shape as NifShapeGeo;
    mesh.visible = !!pose?.length;
    if (!shape.skin || !pose?.length) continue;
    const posed = poseShape(shape.verts, shape.normals, shape.skin, pose);
    const position = mesh.geometry.getAttribute('position') as THREE.BufferAttribute;
    position.copyArray(posed.positions);
    position.needsUpdate = true;
    mesh.geometry.computeVertexNormals();
  }
}

function frame(stage: Stage) {
  stage.weapon.updateMatrixWorld(true);
  const box = new THREE.Box3().setFromObject(stage.weapon);
  if (box.isEmpty()) return;
  const centre = box.getCenter(new THREE.Vector3());
  const size = Math.max(box.getSize(new THREE.Vector3()).length(), 1);
  stage.camera.position.set(centre.x + size * 1.4, centre.y, centre.z + size * 0.3);
  stage.controls.target.copy(centre);
  stage.controls.update();
  stage.framed = true;
}

function unframe(stage: Stage) {
  stage.framed = false;
}

function aim(stage: Stage, camera: number[] | undefined | null, fov: number, sightView: boolean) {
  stage.camera.fov = fov;
  stage.camera.updateProjectionMatrix();
  stage.controls.enabled = !(sightView && camera);
  if (sightView && camera && camera.length >= 12) {
    const pos = new THREE.Vector3(camera[3], camera[7], camera[11]);
    const forward = new THREE.Vector3(camera[1], camera[5], camera[9]);
    if (forward.lengthSq() < 1e-12) forward.set(0, 1, 0);
    else forward.normalize();
    const up = new THREE.Vector3(camera[2], camera[6], camera[10]);
    if (up.lengthSq() < 1e-12) up.set(0, 0, 1);
    else up.normalize();
    stage.camera.position.copy(pos);
    stage.camera.up.copy(up);
    stage.camera.lookAt(pos.clone().addScaledVector(forward, 100));
  } else {
    stage.camera.up.set(0, 0, 1);
  }
}

export default function WeaponViewport(props: WeaponViewportProps) {
  const { weapon, attachment, body, report, sightView, fov, loadWeapon, loadAttachment, loadBody } = props;
  const paneActive = useIsPaneActive();
  const mountRef = useRef<HTMLDivElement>(null);
  const stageRef = useRef<Stage | null>(null);
  const activeRef = useRef(paneActive);
  useEffect(() => { activeRef.current = paneActive; }, [paneActive]);

  useEffect(() => {
    const mount = mountRef.current;
    if (!mount) return;
    const scene = new THREE.Scene();
    scene.background = new THREE.Color(0x17181c);
    const camera = new THREE.PerspectiveCamera(50, (mount.clientWidth || 600) / (mount.clientHeight || 400), 0.1, 1_000_000);
    camera.up.set(0, 0, 1);
    const renderer = new THREE.WebGLRenderer({ antialias: true });
    renderer.setSize(mount.clientWidth || 600, mount.clientHeight || 400);
    renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
    mount.appendChild(renderer.domElement);
    const controls = new OrbitControls(camera, renderer.domElement);
    scene.add(new THREE.AmbientLight(0xffffff, 0.65));
    const key = new THREE.DirectionalLight(0xffffff, 1.0);
    key.position.set(1, 1, 2);
    scene.add(key);
    const stage: Stage = {
      scene, camera, controls, weapon: new THREE.Group(), attachment: new THREE.Group(), body: new THREE.Group(), framed: false,
    };
    scene.add(stage.weapon, stage.attachment, stage.body);
    stageRef.current = stage;
    let raf = 0;
    const animate = () => {
      if (activeRef.current) renderer.render(scene, camera);
      raf = requestAnimationFrame(animate);
    };
    animate();
    const observer = new ResizeObserver(() => {
      const width = mount.clientWidth || 600;
      const height = mount.clientHeight || 400;
      camera.aspect = width / height;
      camera.updateProjectionMatrix();
      renderer.setSize(width, height);
    });
    observer.observe(mount);
    return () => {
      stageRef.current = null;
      cancelAnimationFrame(raf);
      observer.disconnect();
      controls.dispose();
      fill(stage.weapon, null, 0);
      fill(stage.attachment, null, 0);
      fill(stage.body, null, 0);
      renderer.dispose();
      renderer.domElement.remove();
    };
  }, []);

  useEffect(() => {
    const stage = stageRef.current;
    if (stage) unframe(stage);
  }, [weapon]);

  useEffect(() => {
    const stage = stageRef.current;
    return stage ? show(stage.weapon, weapon, COLOURS.weapon, loadWeapon) : undefined;
  }, [weapon, loadWeapon]);

  useEffect(() => {
    const stage = stageRef.current;
    return stage ? show(stage.attachment, attachment, COLOURS.attachment, loadAttachment) : undefined;
  }, [attachment, loadAttachment]);

  useEffect(() => {
    const stage = stageRef.current;
    return stage ? show(stage.body, body, COLOURS.body, loadBody) : undefined;
  }, [body, loadBody]);

  useEffect(() => {
    const stage = stageRef.current;
    if (!stage) return;
    place(stage.weapon, report?.weapon_shapes);
    place(stage.attachment, report?.attachment_shapes);
    poseBody(stage.body, report);
    if (!stage.framed && report) frame(stage);
  }, [report, weapon, attachment, body, loadWeapon, loadAttachment, loadBody]);

  useEffect(() => {
    const stage = stageRef.current;
    if (stage) aim(stage, report?.rig?.camera, fov, sightView);
  }, [sightView, fov, report]);

  useEffect(() => {
    const stage = stageRef.current;
    if (stage && !sightView) frame(stage);
  }, [sightView]);

  return (
    <div className="weapon-viewport">
      <div className="weapon-viewport-mount" ref={mountRef} />
      {sightView && <div className="weapon-crosshair" data-testid="weapon-crosshair" />}
    </div>
  );
}
