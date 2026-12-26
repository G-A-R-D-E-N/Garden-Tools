import * as THREE from 'three';
import type { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import type { HkxBone } from '../../core/backend';
import { followStep, rootPosition, type Vec3 } from '../../util/hkxViewOptions';
import { loopOffsetStep, motionTravel, type MotionState } from '../../util/rootMotionView';

export function createTravelRig(camera: THREE.PerspectiveCamera, controls: OrbitControls) {
  let followTravel = false;
  let travel: Vec3 = [0, 0, 0];
  let boneTravel: Vec3 = [0, 0, 0];
  let extractedTravel: Vec3 = [0, 0, 0];
  let loopOffset: Vec3 = [0, 0, 0];
  let lastMotionFrame = 0;
  let motionState: MotionState | null = null;
  let framedAt: Vec3 = [0, 0, 0];
  let applied: Vec3 = [0, 0, 0];
  let rootOrigin: Vec3 | null = null;
  let originKey = '';

  const retravel = () => {
    travel = [boneTravel[0] + extractedTravel[0], boneTravel[1] + extractedTravel[1], boneTravel[2] + extractedTravel[2]];
  };

  const sync = () => {
    const next = followStep(travel, framedAt, applied, followTravel, loopOffset);
    applied = next.applied;
    const shift = new THREE.Vector3(...next.step);
    if (shift.lengthSq() === 0) return;
    camera.position.add(shift);
    controls.target.add(shift);
  };

  return {
    sync,
    frame(box: THREE.Box3) {
      const size = box.getSize(new THREE.Vector3());
      const center = box.getCenter(new THREE.Vector3());
      const radius = Math.max(size.x, size.y, size.z, 1e-3);
      controls.target.copy(center);
      camera.near = radius / 200;
      camera.far = radius * 200;
      camera.position.set(center.x + radius * 1.9, center.y - radius * 2.3, center.z + radius * 1.5);
      camera.updateProjectionMatrix();
      controls.update();
      framedAt = travel;
      applied = [0, 0, 0];
      loopOffset = [0, 0, 0];
    },
    place(objects: (THREE.Object3D | null)[]) {
      const at = motionState?.at;
      for (const object of objects) {
        if (!object) continue;
        object.position.set(at?.[0] ?? 0, at?.[1] ?? 0, at?.[2] ?? 0);
        object.rotation.set(0, 0, at?.[3] ?? 0);
      }
    },
    setFollow(follow: boolean) {
      followTravel = follow;
      sync();
    },
    forgetRoot() {
      rootOrigin = null;
    },
    trackRoot(bones: HkxBone[], frameKey: string) {
      const root = rootPosition(bones);
      if (!root) return;
      if (frameKey !== originKey || !rootOrigin) {
        originKey = frameKey;
        rootOrigin = root;
      }
      boneTravel = [root[0] - rootOrigin[0], root[1] - rootOrigin[1], root[2] - rootOrigin[2]];
      retravel();
    },
    resetLoop() {
      loopOffset = [0, 0, 0];
      lastMotionFrame = 0;
    },
    setMotion(motion: MotionState | null) {
      if (motion) {
        const nextTravel = motionTravel(motion.at, motion.shape.origin);
        loopOffset = loopOffsetStep(loopOffset, motion.frame, lastMotionFrame, motion.frameCount, motion.playing, followTravel, motion.shape.net,
                                    nextTravel, extractedTravel);
        lastMotionFrame = motion.frame;
        extractedTravel = nextTravel;
      } else {
        extractedTravel = [0, 0, 0];
        lastMotionFrame = 0;
      }
      motionState = motion;
      retravel();
    },
  };
}
