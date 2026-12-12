import * as THREE from 'three';
import { LIFT, buildBuffers, type NavSelection } from './navmeshBuffers';
import { setVertices, type NavModel, type NavVertex } from './navmeshModel';
import { nearestPoint, nearestSegment, nearestTriangle, rayPlaneZ, type Ray } from './navmeshPick';

export type NavTool = 'vertex' | 'edge' | 'triangle' | 'add';

export interface ViewportSceneApi { scene: THREE.Scene; camera: THREE.Camera; canvas: HTMLElement; worldCenter: THREE.Vector3 }

export interface OverlayState { active: boolean; tool: NavTool; model: NavModel | null; selection: NavSelection }

export interface OverlayHandlers {
  state: () => OverlayState;
  onSelect: (selection: NavSelection) => void;
  onMove: (model: NavModel, done: boolean) => void;
  onAddVertex: (point: NavVertex) => void;
  onKey: (event: KeyboardEvent) => boolean;
}

const PICK_RADIUS = 10;
const CLICK_PIXELS = 5;
const CLICK_MS = 400;

export function attachNavmeshOverlay(api: ViewportSceneApi, handlers: OverlayHandlers) {
  const { scene, camera, canvas: dom, worldCenter } = api;
  const group = new THREE.Group();
  group.renderOrder = 10;
  scene.add(group);

  const triMaterial = new THREE.MeshBasicMaterial({
    vertexColors: true, transparent: true, opacity: 0.6, side: THREE.DoubleSide, depthWrite: false,
    polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -2,
  });
  const edgeMaterial = new THREE.LineBasicMaterial({ color: 0x0b1220 });
  const selectedEdgeMaterial = new THREE.LineBasicMaterial({ color: 0x00e5ff, depthTest: false });
  const coverMaterial = new THREE.LineBasicMaterial({ color: 0xff6a00, depthTest: false });
  const pointMaterial = new THREE.PointsMaterial({ size: 7, sizeAttenuation: false, vertexColors: true, depthTest: false });
  const triMesh = new THREE.Mesh(new THREE.BufferGeometry(), triMaterial);
  const edgeLines = new THREE.LineSegments(new THREE.BufferGeometry(), edgeMaterial);
  const selectedLine = new THREE.LineSegments(new THREE.BufferGeometry(), selectedEdgeMaterial);
  const points = new THREE.Points(new THREE.BufferGeometry(), pointMaterial);
  const coverLines = new THREE.LineSegments(new THREE.BufferGeometry(), coverMaterial);
  for (const o of [triMesh, edgeLines, coverLines, selectedLine, points]) {
    o.frustumCulled = false;
    o.renderOrder = 10;
    group.add(o);
  }

  const setAttr = (obj: THREE.BufferGeometry, name: string, data: Float32Array) => {
    obj.setAttribute(name, new THREE.BufferAttribute(data, 3));
    obj.computeBoundingSphere();
  };

  const offset = [worldCenter.x, worldCenter.y, worldCenter.z] as const;
  const refresh = () => {
    const s = handlers.state();
    group.visible = s.active && s.model !== null;
    if (!s.model) return;
    const b = buildBuffers(s.model, s.selection, offset);
    for (const [geometry, name, data] of [
      [triMesh.geometry, 'position', b.trianglePositions], [triMesh.geometry, 'color', b.triangleColours],
      [edgeLines.geometry, 'position', b.edgePositions], [points.geometry, 'position', b.vertexPositions],
      [points.geometry, 'color', b.vertexColours], [selectedLine.geometry, 'position', b.selectedEdge],
      [coverLines.geometry, 'position', b.coverEdges],
    ] as const) setAttr(geometry, name, data);
  };

  const raycaster = new THREE.Raycaster();
  const rect = () => dom.getBoundingClientRect();
  const aim = (e: PointerEvent | MouseEvent) => {
    const r = rect();
    raycaster.setFromCamera(new THREE.Vector2(((e.clientX - r.left) / r.width) * 2 - 1,
      -((e.clientY - r.top) / r.height) * 2 + 1), camera);
  };
  const rayAt = (e: PointerEvent | MouseEvent): Ray => {
    aim(e);
    const { origin, direction } = raycaster.ray;
    return {
      origin: [origin.x + worldCenter.x, origin.y + worldCenter.y, origin.z + worldCenter.z],
      dir: [direction.x, direction.y, direction.z],
    };
  };
  const project = (v: NavVertex) => {
    const p = new THREE.Vector3(v[0] - worldCenter.x, v[1] - worldCenter.y, v[2] - worldCenter.z + LIFT).project(camera);
    if (p.z > 1) return null;
    const r = rect();
    return { x: ((p.x + 1) / 2) * r.width, y: ((1 - p.y) / 2) * r.height };
  };
  const local = (e: PointerEvent | MouseEvent) => ({ x: e.clientX - rect().left, y: e.clientY - rect().top });

  const vertexAt = (model: NavModel, e: PointerEvent) =>
    nearestPoint(model.vertices.map(project), local(e), PICK_RADIUS);
  const edgeAt = (model: NavModel, e: PointerEvent): [number, number] | null => {
    const pairs: [number, number][] = [];
    for (const t of model.triangles) for (let s = 0; s < 3; s += 1) pairs.push([t.v[s], t.v[(s + 1) % 3]]);
    const segments = pairs.map(([a, b]) => {
      const pa = model.vertices[a] && project(model.vertices[a]);
      const pb = model.vertices[b] && project(model.vertices[b]);
      return pa && pb ? [pa, pb] as [typeof pa, typeof pb] : null;
    });
    const hit = nearestSegment(segments, local(e), PICK_RADIUS);
    return hit === null ? null : pairs[hit];
  };
  const triangleAt = (model: NavModel, e: PointerEvent) =>
    nearestTriangle(model.triangles.map(t => {
      const p = t.v.map(i => model.vertices[i]);
      return p.every(Boolean) ? [p[0], p[1], p[2]] as [number[], number[], number[]] : null;
    }), rayAt(e));
  const surfaceAt = (model: NavModel, e: PointerEvent): NavVertex | null => {
    aim(e);
    const meshes: THREE.Object3D[] = [];
    scene.traverse(o => { if ((o as THREE.Mesh).isMesh && !group.children.includes(o)) meshes.push(o); });
    const hit = raycaster.intersectObjects(meshes, false)[0];
    if (hit) return [hit.point.x + worldCenter.x, hit.point.y + worldCenter.y, hit.point.z + worldCenter.z];
    const mean = model.vertices.length ? model.vertices.reduce((s, v) => s + v[2], 0) / model.vertices.length : 0;
    return rayPlaneZ(rayAt(e), mean);
  };

  const toggle = (list: number[], i: number, add: boolean) =>
    add ? (list.includes(i) ? list.filter(x => x !== i) : [...list, i]) : [i];

  let down: { x: number; y: number; t: number } | null = null;
  let drag: { start: NavModel; origin: NavVertex; z: number; moved: boolean } | null = null;

  const onDown = (e: PointerEvent) => {
    const s = handlers.state();
    if (!s.active || !s.model || e.target !== dom || e.button !== 0) return;
    down = { x: e.clientX, y: e.clientY, t: e.timeStamp };
    if (s.tool !== 'vertex') return;
    const hit = vertexAt(s.model, e);
    if (hit === null) return;
    e.stopPropagation();
    if (!s.selection.vertices.includes(hit)) {
      handlers.onSelect({ vertices: toggle(s.selection.vertices, hit, e.shiftKey), triangles: [], edge: null });
    }
    const v = s.model.vertices[hit];
    const start = rayPlaneZ(rayAt(e), v[2]);
    if (start) drag = { start: s.model, origin: start, z: v[2], moved: false };
  };
  const onMovePointer = (e: PointerEvent) => {
    if (!drag) return;
    const s = handlers.state();
    const at = rayPlaneZ(rayAt(e), drag.z);
    if (!at) return;
    const delta = [at[0] - drag.origin[0], at[1] - drag.origin[1]];
    if (!drag.moved && Math.hypot(e.clientX - (down?.x ?? e.clientX), e.clientY - (down?.y ?? e.clientY)) < CLICK_PIXELS) return;
    drag.moved = true;
    const moves = new Map<number, NavVertex>();
    for (const i of s.selection.vertices) {
      const v = drag.start.vertices[i];
      if (v) moves.set(i, [v[0] + delta[0], v[1] + delta[1], v[2]]);
    }
    handlers.onMove(setVertices(drag.start, moves), false);
  };
  const onUp = (e: PointerEvent) => {
    const s = handlers.state();
    const wasDrag = drag;
    drag = null;
    if (wasDrag?.moved) {
      handlers.onMove(handlers.state().model ?? wasDrag.start, true);
      down = null;
      return;
    }
    if (!s.active || !s.model || e.target !== dom || e.button !== 0 || !down) return;
    const click = Math.hypot(e.clientX - down.x, e.clientY - down.y) <= CLICK_PIXELS && e.timeStamp - down.t <= CLICK_MS;
    down = null;
    if (!click) return;
    if (s.tool === 'vertex') {
      const hit = vertexAt(s.model, e);
      if (hit === null) { if (!e.shiftKey) handlers.onSelect({ vertices: [], triangles: [], edge: null }); return; }
      handlers.onSelect({ vertices: toggle(s.selection.vertices, hit, e.shiftKey), triangles: [], edge: null });
    } else if (s.tool === 'edge') {
      handlers.onSelect({ vertices: [], triangles: [], edge: edgeAt(s.model, e) });
    } else if (s.tool === 'triangle') {
      const hit = triangleAt(s.model, e);
      handlers.onSelect(hit === null ? { vertices: [], triangles: [], edge: null }
        : { vertices: [], triangles: toggle(s.selection.triangles, hit, e.shiftKey), edge: null });
    } else {
      const p = surfaceAt(s.model, e);
      if (p) handlers.onAddVertex(p);
    }
  };
  const onKey = (e: KeyboardEvent) => {
    if (handlers.onKey(e)) { e.preventDefault(); e.stopPropagation(); }
  };

  const pointer = [['pointerdown', onDown], ['pointermove', onMovePointer], ['pointerup', onUp]] as const;
  for (const [name, handler] of pointer) window.addEventListener(name, handler, true);
  window.addEventListener('keydown', onKey, true);
  refresh();

  return {
    refresh,
    dispose() {
      for (const [name, handler] of pointer) window.removeEventListener(name, handler, true);
      window.removeEventListener('keydown', onKey, true);
      scene.remove(group);
      for (const o of [triMesh, edgeLines, coverLines, selectedLine, points]) o.geometry.dispose();
      for (const m of [triMaterial, edgeMaterial, selectedEdgeMaterial, coverMaterial, pointMaterial]) m.dispose();
    },
  };
}
