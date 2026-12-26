import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import type { HkxBone } from '../../core/backend';
import type { RagdollScene } from './skeleton/hkxRagdollScene';
import type { MeshMode } from '../../util/hkxViewOptions';
import type { MotionState } from '../../util/rootMotionView';
import { createBodyLayer, type HkxBody } from './hkxViewBody';
import { createOverlayLayer, createSkeletonLayer } from './hkxViewLines';
import { createTravelRig } from './hkxViewTravel';

export interface HkxView {
  setBones(bones: HkxBone[] | null, frameKey: string): void;
  setReference(bones: HkxBone[] | null): void;
  setFollow(follow: boolean): void;
  setMotion(motion: MotionState | null): void;
  setMotionVisible(visible: boolean): void;
  setMesh(mode: MeshMode, wireframe: boolean): void;
  setRagdoll(scene: RagdollScene | null, frameKey: string): void;
  setBody(body: HkxBody | null): void;
  poseBody(bones: HkxBone[] | null, bindPose: boolean): number;
  setActive(active: boolean): void;
  dispose(): void;
}

function createStage(mount: HTMLDivElement) {
  const width = mount.clientWidth || 600;
  const height = mount.clientHeight || 400;

  const scene = new THREE.Scene();
  scene.background = new THREE.Color(0x17181c);

  const camera = new THREE.PerspectiveCamera(50, width / height, 0.01, 1_000_000);
  camera.up.set(0, 0, 1);

  const renderer = new THREE.WebGLRenderer({ antialias: true });
  renderer.setSize(width, height);
  renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
  mount.appendChild(renderer.domElement);

  const controls = new OrbitControls(camera, renderer.domElement);
  controls.enableDamping = true;
  controls.dampingFactor = 0.08;

  scene.add(new THREE.AmbientLight(0xffffff, 0.65));
  const key = new THREE.DirectionalLight(0xffffff, 1.0);
  key.position.set(1, 1, 2);
  scene.add(key);

  let raf = 0;
  let active = true;
  const animate = () => {
    if (!active) { raf = 0; return; }
    controls.update();
    renderer.render(scene, camera);
    raf = requestAnimationFrame(animate);
  };
  animate();

  const onResize = () => {
    const w = mount.clientWidth || 600;
    const h = mount.clientHeight || 400;
    camera.aspect = w / h;
    camera.updateProjectionMatrix();
    renderer.setSize(w, h);
  };
  const ro = new ResizeObserver(onResize);
  ro.observe(mount);

  return {
    scene,
    camera,
    controls,
    setActive(next: boolean) {
      active = next;
      if (!active) {
        if (raf) { cancelAnimationFrame(raf); raf = 0; }
      } else if (!raf) {
        animate();
      }
    },
    stop() {
      active = false;
      cancelAnimationFrame(raf);
      ro.disconnect();
      controls.dispose();
    },
    release() {
      renderer.dispose();
      if (renderer.domElement.parentElement === mount) mount.removeChild(renderer.domElement);
    },
  };
}

export function createView(mount: HTMLDivElement): HkxView {
  const stage = createStage(mount);
  const skeleton = createSkeletonLayer(stage.scene);
  const overlay = createOverlayLayer(stage.scene);
  const bodyLayer = createBodyLayer(stage.scene);
  const rig = createTravelRig(stage.camera, stage.controls);
  let framedKey = '';
  let boneBox: THREE.Box3 | null = null;

  const place = () => rig.place([skeleton.lines(), bodyLayer.group()]);

  return {
    setBody(body) {
      const group = bodyLayer.set(body);
      if (!group) return;
      place();
      const box = new THREE.Box3().setFromObject(group);
      if (boneBox) box.union(boneBox);
      if (!box.isEmpty()) rig.frame(box);
    },
    poseBody: (bones, bindPose) => bodyLayer.pose(bindPose ? null : bones),
    setBones(bones, frameKey) {
      if (!bones || bones.length === 0) {
        skeleton.setBones(null);
        rig.forgetRoot();
        return;
      }
      boneBox = new THREE.Box3().setFromPoints(bones.map(b => new THREE.Vector3(...b.translation)));
      if (overlay.shape() && !overlay.hadBox()) overlay.rebuild(overlay.shape(), boneBox);
      skeleton.setBones(bones);
      place();
      rig.trackRoot(bones, frameKey);
      if (frameKey !== framedKey) {
        framedKey = frameKey;
        rig.frame(boneBox.clone());
      }
      rig.sync();
    },
    setReference: skeleton.setReference,
    setFollow: rig.setFollow,
    setMotion(motion) {
      const shape = motion?.shape ?? null;
      if (shape !== overlay.shape()) {
        overlay.rebuild(shape, boneBox);
        rig.resetLoop();
      }
      rig.setMotion(motion);
      place();
      rig.sync();
    },
    setMotionVisible: overlay.setVisible,
    setMesh: bodyLayer.setMesh,
    setRagdoll(ragdoll, frameKey) {
      skeleton.setRagdoll(ragdoll);
      if (!ragdoll || skeleton.lines() || frameKey === framedKey || ragdoll.bodies.length === 0) return;
      framedKey = frameKey;
      rig.frame(new THREE.Box3().setFromPoints(ragdoll.bodies.map(b => new THREE.Vector3(...b.position))));
    },
    setActive: stage.setActive,
    dispose() {
      stage.stop();
      skeleton.dispose();
      overlay.dispose();
      bodyLayer.dispose();
      stage.release();
    },
  };
}
