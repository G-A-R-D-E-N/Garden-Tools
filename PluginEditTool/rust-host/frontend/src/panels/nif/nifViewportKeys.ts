import * as THREE from 'three';

const YAW_STEP = 0.15;
const PITCH_STEP = 0.12;
const ZOOM_STEP = 0.87;
const POLE_GAP = 0.05;

export type ViewPose = { position: THREE.Vector3; target: THREE.Vector3 };
type Orbit = { target: THREE.Vector3; enableDamping: boolean; update: () => unknown };

function clearOrbitMotion(controls: Orbit) {
  const damping = controls.enableDamping;
  controls.enableDamping = false;
  controls.update();
  controls.enableDamping = damping;
}

function orbit(camera: THREE.Camera, target: THREE.Vector3, yaw: number, pitch: number, zoom: number) {
  const offset = camera.position.clone().sub(target);
  const radius = offset.length();
  if (!radius) return;
  const theta = Math.atan2(offset.y, offset.x) + yaw;
  const polar = Math.acos(offset.z / radius);
  const phi = pitch ? THREE.MathUtils.clamp(polar + pitch, POLE_GAP, Math.PI - POLE_GAP) : polar;
  const next = radius * zoom;
  offset.set(next * Math.sin(phi) * Math.cos(theta), next * Math.sin(phi) * Math.sin(theta), next * Math.cos(phi));
  camera.position.copy(target).add(offset);
}

const MOVES: Record<string, readonly [number, number, number]> = {
  ArrowLeft: [-YAW_STEP, 0, 1],
  ArrowRight: [YAW_STEP, 0, 1],
  ArrowUp: [0, -PITCH_STEP, 1],
  ArrowDown: [0, PITCH_STEP, 1],
  '+': [0, 0, ZOOM_STEP],
  '=': [0, 0, ZOOM_STEP],
  '-': [0, 0, 1 / ZOOM_STEP],
};

export function attachViewportKeys(
  mount: HTMLElement, camera: THREE.Camera, controls: Orbit, home: ViewPose, toggleWireframe: () => void,
) {
  const onKeyDown = (event: KeyboardEvent) => {
    if (event.ctrlKey || event.metaKey || event.altKey) return;
    const key = event.key.length === 1 ? event.key.toLowerCase() : event.key;
    const move = MOVES[key];
    if (move) orbit(camera, controls.target, ...move);
    else if (key === 'r' || key === '0') {
      clearOrbitMotion(controls);
      camera.position.copy(home.position);
      controls.target.copy(home.target);
    } else if (key === 'w') toggleWireframe();
    else return;
    event.preventDefault();
    controls.update();
  };
  const onPointerDown = () => mount.focus({ preventScroll: true });
  mount.addEventListener('keydown', onKeyDown);
  mount.addEventListener('pointerdown', onPointerDown);
  return () => {
    mount.removeEventListener('keydown', onKeyDown);
    mount.removeEventListener('pointerdown', onPointerDown);
  };
}
