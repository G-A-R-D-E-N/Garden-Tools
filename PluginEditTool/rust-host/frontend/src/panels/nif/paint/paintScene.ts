import type { RefObject } from 'react';
import * as THREE from 'three';
import type { NifGeo, NifShapeGeo } from '../nifGeo';
import { attachViewportKeys, type ViewPose } from '../nifViewportKeys';
import { createStage } from '../nifViewportScene';
import { MAX_STROKE_POINTS, type PaintPoint } from './paintModel';

export interface PaintHandlers {
  start: (point: PaintPoint, shift: boolean) => boolean;
  move: (point: PaintPoint) => void;
  end: () => void;
  resize: (factor: number) => void;
  toggleWireframe: () => void;
}

export interface PaintScene {
  setActive: (block: number) => void;
  setColours: (block: number, colours: Float32Array) => void;
  setBrush: (radius: number) => void;
  setTrail: (points: PaintPoint[]) => void;
  setWireframe: (on: boolean) => void;
  setRunning: (on: boolean) => void;
  dispose: () => ViewPose;
}

function cornerGeometry(shape: NifShapeGeo): THREE.BufferGeometry {
  const corners = (values: number[]) => {
    const out = new Float32Array(shape.tris.length * 3);
    shape.tris.forEach((vertex, i) => out.set(values.slice(vertex * 3, vertex * 3 + 3), i * 3));
    return out;
  };
  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute('position', new THREE.BufferAttribute(corners(shape.verts), 3));
  if (shape.normals.length === shape.verts.length) {
    geometry.setAttribute('normal', new THREE.BufferAttribute(corners(shape.normals), 3));
  } else {
    geometry.computeVertexNormals();
  }
  geometry.setAttribute('color', new THREE.BufferAttribute(new Float32Array(shape.tris.length * 3).fill(0.6), 3));
  return geometry;
}

function buildPaintShapes(geo: NifGeo, reference: NifGeo | null) {
  const group = new THREE.Group();
  const box = new THREE.Box3();
  const owned: { dispose: () => void }[] = [];
  const meshes = new Map<number, THREE.Mesh>();
  const wires: THREE.LineSegments[] = [];
  for (const shape of geo.shapes) {
    if (shape.block === undefined || !shape.verts.length || !shape.tris.length) continue;
    const geometry = cornerGeometry(shape);
    const material = new THREE.MeshStandardMaterial({
      vertexColors: true, side: THREE.DoubleSide, polygonOffset: true, polygonOffsetFactor: 1, polygonOffsetUnits: 1,
    });
    const mesh = new THREE.Mesh(geometry, material);
    const edges = new THREE.WireframeGeometry(geometry);
    const line = new THREE.LineBasicMaterial({ color: 0x101014, transparent: true, opacity: 0.5 });
    const wire = new THREE.LineSegments(edges, line);
    wire.visible = false;
    group.add(mesh, wire);
    geometry.computeBoundingBox();
    if (geometry.boundingBox) box.union(geometry.boundingBox);
    meshes.set(shape.block, mesh);
    wires.push(wire);
    owned.push(geometry, material, edges, line);
  }
  for (const shape of reference?.shapes ?? []) {
    if (!shape.verts.length || !shape.tris.length) continue;
    const geometry = cornerGeometry(shape);
    const material = new THREE.MeshStandardMaterial({
      color: 0xd9c3a5, transparent: true, opacity: 0.3, depthWrite: false, side: THREE.DoubleSide,
    });
    group.add(new THREE.Mesh(geometry, material));
    owned.push(geometry, material);
  }
  return { group, box, owned, meshes, wires };
}

export function mountPaintScene(
  mount: HTMLDivElement, geo: NifGeo, reference: NifGeo | null, handlers: RefObject<PaintHandlers>, pose: ViewPose | null,
): PaintScene {
  const { scene, camera, renderer, controls } = createStage(mount);
  const { group, box, owned, meshes, wires } = buildPaintShapes(geo, reference);
  scene.add(group);

  const center = box.isEmpty() ? new THREE.Vector3() : box.getCenter(new THREE.Vector3());
  const size = box.isEmpty() ? new THREE.Vector3(1, 1, 1) : box.getSize(new THREE.Vector3());
  const radius = Math.max(size.x, size.y, size.z, 1e-3);
  camera.near = radius / 200;
  camera.far = radius * 200;
  camera.position.set(center.x, center.y + radius * 2.2, center.z + radius * 0.4);
  controls.target.copy(center);
  camera.updateProjectionMatrix();
  const home = { position: camera.position.clone(), target: center.clone() };
  if (pose) {
    camera.position.copy(pose.position);
    controls.target.copy(pose.target);
  }
  controls.update();

  const sphere = new THREE.SphereGeometry(1, 20, 12);
  const sphereMaterial = new THREE.MeshBasicMaterial({ color: 0xffffff, wireframe: true, transparent: true, opacity: 0.2, depthWrite: false });
  const cursor = new THREE.Mesh(sphere, sphereMaterial);
  cursor.visible = false;
  const trail = new THREE.BufferGeometry();
  const trailPoints = new THREE.BufferAttribute(new Float32Array(MAX_STROKE_POINTS * 3), 3);
  trail.setAttribute('position', trailPoints);
  const trailMaterial = new THREE.PointsMaterial({ color: 0xffffff, size: radius * 0.012, sizeAttenuation: true, depthTest: false });
  const dots = new THREE.Points(trail, trailMaterial);
  dots.visible = false;
  dots.frustumCulled = false;
  scene.add(cursor, dots);
  owned.push(sphere, sphereMaterial, trail, trailMaterial);

  let active = -1;
  let dragging = false;
  let held = false;
  const raycaster = new THREE.Raycaster();
  const cast = (event: PointerEvent): PaintPoint | null => {
    const mesh = meshes.get(active);
    const rect = renderer.domElement.getBoundingClientRect();
    if (!mesh || !rect.width || !rect.height) return null;
    raycaster.setFromCamera(new THREE.Vector2(((event.clientX - rect.left) / rect.width) * 2 - 1,
      -((event.clientY - rect.top) / rect.height) * 2 + 1), camera);
    const hit = raycaster.intersectObject(mesh, false)[0];
    return hit ? [hit.point.x, hit.point.y, hit.point.z] : null;
  };
  const onDown = (event: PointerEvent) => {
    if (event.button !== 0 || event.altKey || event.ctrlKey || event.metaKey) return;
    const point = cast(event);
    if (!point) return;
    held = true;
    controls.enabled = false;
    mount.focus({ preventScroll: true });
    renderer.domElement.setPointerCapture?.(event.pointerId);
    dragging = handlers.current.start(point, event.shiftKey);
  };
  const onMove = (event: PointerEvent) => {
    const point = cast(event);
    cursor.visible = point !== null;
    if (!point) return;
    cursor.position.set(...point);
    if (dragging) handlers.current.move(point);
  };
  const onUp = () => {
    if (!held) return;
    held = false;
    controls.enabled = true;
    if (dragging) {
      dragging = false;
      handlers.current.end();
    }
  };
  const onKey = (event: KeyboardEvent) => {
    if (event.key !== '[' && event.key !== ']') return;
    event.preventDefault();
    handlers.current.resize(event.key === ']' ? 1.2 : 1 / 1.2);
  };
  mount.addEventListener('pointerdown', onDown, { capture: true });
  mount.addEventListener('pointermove', onMove);
  window.addEventListener('pointerup', onUp);
  window.addEventListener('pointercancel', onUp);
  mount.addEventListener('keydown', onKey);
  const detachKeys = attachViewportKeys(mount, camera, controls, home, () => handlers.current.toggleWireframe());

  let raf = 0;
  let cancelled = false;
  let running = true;
  const animate = () => {
    if (cancelled || !running) { raf = 0; return; }
    controls.update();
    renderer.render(scene, camera);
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

  return {
    setActive: block => { active = block; },
    setColours: (block, colours) => {
      const attribute = meshes.get(block)?.geometry.getAttribute('color') as THREE.BufferAttribute | undefined;
      if (!attribute || attribute.array.length !== colours.length) return;
      (attribute.array as Float32Array).set(colours);
      attribute.needsUpdate = true;
    },
    setBrush: size => { cursor.scale.setScalar(size); },
    setTrail: points => {
      points.forEach((point, i) => trailPoints.setXYZ(i, ...point));
      trailPoints.needsUpdate = true;
      trail.setDrawRange(0, points.length);
      dots.visible = points.length > 0;
    },
    setWireframe: on => { wires.forEach(wire => { wire.visible = on; }); },
    setRunning: on => {
      running = on;
      if (!on && raf) { cancelAnimationFrame(raf); raf = 0; }
      else if (on && !raf && !cancelled) animate();
    },
    dispose: () => {
      cancelled = true;
      cancelAnimationFrame(raf);
      observer.disconnect();
      detachKeys();
      mount.removeEventListener('pointerdown', onDown, { capture: true });
      mount.removeEventListener('pointermove', onMove);
      window.removeEventListener('pointerup', onUp);
      window.removeEventListener('pointercancel', onUp);
      mount.removeEventListener('keydown', onKey);
      const view = { position: camera.position.clone(), target: controls.target.clone() };
      controls.dispose();
      owned.forEach(item => item.dispose());
      renderer.dispose();
      if (renderer.domElement.parentElement === mount) mount.removeChild(renderer.domElement);
      return view;
    },
  };
}
