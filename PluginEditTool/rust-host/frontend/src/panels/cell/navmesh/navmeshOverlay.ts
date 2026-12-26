import * as THREE from 'three';
import { LIFT, buildBuffers, type NavSelection } from './navmeshBuffers';
import { setVertices, type NavModel, type NavVertex } from './navmeshModel';
import { nearestPoint, nearestSegment, nearestTriangle, rayPlaneZ, type Ray } from './navmeshPick';
import type { NavTool } from './navmeshShared';

export type { NavTool } from './navmeshShared';

export interface ViewportSceneApi { scene: THREE.Scene; camera: THREE.Camera; canvas: HTMLElement; worldCenter: THREE.Vector3 }

export interface OverlayState {
  active: boolean; shown: boolean; editing: boolean; tool: NavTool; model: NavModel | null; selection: NavSelection;
}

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
const EDGE_COLOUR = 0x0b1220;
const SELECTED_EDGE_COLOUR = 0x00e5ff;
const COVER_EDGE_COLOUR = 0xff6a00;

function createOverlayDrawing(scene: THREE.Scene, offset: readonly [number, number, number]) {
  const group = new THREE.Group();
  group.renderOrder = 10;
  scene.add(group);

  const triMaterial = new THREE.MeshBasicMaterial({
    vertexColors: true, transparent: true, opacity: 0.6, side: THREE.DoubleSide, depthWrite: false,
    polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -2,
  });
  const edgeMaterial = new THREE.LineBasicMaterial({ color: EDGE_COLOUR });
  const selectedEdgeMaterial = new THREE.LineBasicMaterial({ color: SELECTED_EDGE_COLOUR, depthTest: false });
  const coverMaterial = new THREE.LineBasicMaterial({ color: COVER_EDGE_COLOUR, depthTest: false });
  const pointMaterial = new THREE.PointsMaterial({ size: 7, sizeAttenuation: false, vertexColors: true, depthTest: false });
  const triMesh = new THREE.Mesh(new THREE.BufferGeometry(), triMaterial);
  const edgeLines = new THREE.LineSegments(new THREE.BufferGeometry(), edgeMaterial);
  const selectedLine = new THREE.LineSegments(new THREE.BufferGeometry(), selectedEdgeMaterial);
  const points = new THREE.Points(new THREE.BufferGeometry(), pointMaterial);
  const coverLines = new THREE.LineSegments(new THREE.BufferGeometry(), coverMaterial);
  const objects = [triMesh, edgeLines, coverLines, selectedLine, points];
  for (const o of objects) {
    o.frustumCulled = false;
    o.renderOrder = 10;
    group.add(o);
  }

  const setAttr = (obj: THREE.BufferGeometry, name: string, data: Float32Array) => {
    obj.setAttribute(name, new THREE.BufferAttribute(data, 3));
    obj.computeBoundingSphere();
  };

  const refresh = (s: OverlayState) => {
    group.visible = s.shown && s.model !== null;
    points.visible = s.editing;
    selectedLine.visible = s.editing;
    if (!s.model) return;
    const b = buildBuffers(s.model, s.selection, offset);
    for (const [geometry, name, data] of [
      [triMesh.geometry, 'position', b.trianglePositions], [triMesh.geometry, 'color', b.triangleColours],
      [edgeLines.geometry, 'position', b.edgePositions], [points.geometry, 'position', b.vertexPositions],
      [points.geometry, 'color', b.vertexColours], [selectedLine.geometry, 'position', b.selectedEdge],
      [coverLines.geometry, 'position', b.coverEdges],
    ] as const) setAttr(geometry, name, data);
  };

  const dispose = () => {
    scene.remove(group);
    for (const o of objects) o.geometry.dispose();
    for (const m of [triMaterial, edgeMaterial, selectedEdgeMaterial, coverMaterial, pointMaterial]) m.dispose();
  };
  return { group, refresh, dispose };
}

function createOverlayPicker(api: ViewportSceneApi, group: THREE.Group) {
  const { scene, camera, canvas: dom, worldCenter } = api;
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
  return { rayAt, vertexAt, edgeAt, triangleAt, surfaceAt };
}

type OverlayPicker = ReturnType<typeof createOverlayPicker>;

const toggle = (list: number[], i: number, add: boolean) =>
  add ? (list.includes(i) ? list.filter(x => x !== i) : [...list, i]) : [i];

function clickSelect(s: OverlayState & { model: NavModel }, e: PointerEvent, pick: OverlayPicker, handlers: OverlayHandlers) {
  if (s.tool === 'vertex') {
    const hit = pick.vertexAt(s.model, e);
    if (hit === null) { if (!e.shiftKey) handlers.onSelect({ vertices: [], triangles: [], edge: null }); return; }
    handlers.onSelect({ vertices: toggle(s.selection.vertices, hit, e.shiftKey), triangles: [], edge: null });
  } else if (s.tool === 'edge') {
    handlers.onSelect({ vertices: [], triangles: [], edge: pick.edgeAt(s.model, e) });
  } else if (s.tool === 'triangle') {
    const hit = pick.triangleAt(s.model, e);
    handlers.onSelect(hit === null ? { vertices: [], triangles: [], edge: null }
      : { vertices: [], triangles: toggle(s.selection.triangles, hit, e.shiftKey), edge: null });
  } else {
    const p = pick.surfaceAt(s.model, e);
    if (p) handlers.onAddVertex(p);
  }
}

interface PointerContext {
  dom: HTMLElement;
  pick: OverlayPicker;
  handlers: OverlayHandlers;
  down: { x: number; y: number; t: number } | null;
  pickedOnDown: boolean;
  drag: { start: NavModel; origin: NavVertex; z: number; moved: boolean } | null;
}

function pointerDown(c: PointerContext, e: PointerEvent) {
  const s = c.handlers.state();
  if (!s.active || !s.model || e.target !== c.dom || e.button !== 0) return;
  c.down = { x: e.clientX, y: e.clientY, t: e.timeStamp };
  c.pickedOnDown = false;
  if (s.tool !== 'vertex') return;
  const hit = c.pick.vertexAt(s.model, e);
  if (hit === null) return;
  e.stopPropagation();
  if (!s.selection.vertices.includes(hit)) {
    c.pickedOnDown = true;
    c.handlers.onSelect({ vertices: toggle(s.selection.vertices, hit, e.shiftKey), triangles: [], edge: null });
  }
  const v = s.model.vertices[hit];
  const start = rayPlaneZ(c.pick.rayAt(e), v[2]);
  if (start) c.drag = { start: s.model, origin: start, z: v[2], moved: false };
}

function pointerMove(c: PointerContext, e: PointerEvent) {
  const drag = c.drag;
  if (!drag) return;
  const at = rayPlaneZ(c.pick.rayAt(e), drag.z);
  if (!at) return;
  const from = c.down ?? { x: e.clientX, y: e.clientY };
  if (!drag.moved && Math.hypot(e.clientX - from.x, e.clientY - from.y) < CLICK_PIXELS) return;
  drag.moved = true;
  const delta = [at[0] - drag.origin[0], at[1] - drag.origin[1]];
  const moves = new Map<number, NavVertex>();
  for (const i of c.handlers.state().selection.vertices) {
    const v = drag.start.vertices[i];
    if (v) moves.set(i, [v[0] + delta[0], v[1] + delta[1], v[2]]);
  }
  c.handlers.onMove(setVertices(drag.start, moves), false);
}

function pointerUp(c: PointerContext, e: PointerEvent) {
  const s = c.handlers.state();
  const wasDrag = c.drag;
  c.drag = null;
  if (wasDrag?.moved) {
    c.handlers.onMove(c.handlers.state().model ?? wasDrag.start, true);
    c.down = null;
    return;
  }
  const down = c.down;
  if (!s.active || !s.model || e.target !== c.dom || e.button !== 0 || !down) return;
  c.down = null;
  const click = Math.hypot(e.clientX - down.x, e.clientY - down.y) <= CLICK_PIXELS && e.timeStamp - down.t <= CLICK_MS;
  if (click && !c.pickedOnDown) clickSelect({ ...s, model: s.model }, e, c.pick, c.handlers);
}

function createPointerHandlers(dom: HTMLElement, pick: OverlayPicker, handlers: OverlayHandlers) {
  const c: PointerContext = { dom, pick, handlers, down: null, drag: null, pickedOnDown: false };
  return [
    ['pointerdown', (e: PointerEvent) => pointerDown(c, e)],
    ['pointermove', (e: PointerEvent) => pointerMove(c, e)],
    ['pointerup', (e: PointerEvent) => pointerUp(c, e)],
  ] as const;
}

export function attachNavmeshOverlay(api: ViewportSceneApi, handlers: OverlayHandlers) {
  const { worldCenter } = api;
  const drawing = createOverlayDrawing(api.scene, [worldCenter.x, worldCenter.y, worldCenter.z]);
  const pointer = createPointerHandlers(api.canvas, createOverlayPicker(api, drawing.group), handlers);
  const onKey = (e: KeyboardEvent) => {
    if (handlers.onKey(e)) { e.preventDefault(); e.stopPropagation(); }
  };
  const refresh = () => drawing.refresh(handlers.state());

  for (const [name, handler] of pointer) window.addEventListener(name, handler, true);
  window.addEventListener('keydown', onKey, true);
  refresh();

  return {
    refresh,
    dispose() {
      for (const [name, handler] of pointer) window.removeEventListener(name, handler, true);
      window.removeEventListener('keydown', onKey, true);
      drawing.dispose();
    },
  };
}
