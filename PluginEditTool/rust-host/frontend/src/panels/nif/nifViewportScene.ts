import type { RefObject } from 'react';
import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { billboardMatrix, shapeWorldMatrix, vertsCentroid } from '../../util/billboard';
import { makeEffectMaterial, applyVertexColors } from '../../util/effectMaterial';
import { applyShapeTextures, plainShapeMaterial } from '../../util/shapeTextures';
import { placeCollisionPoints, type CollisionGeo } from '../../util/collisionGeometry';
import type { NifGeo, NifShapeGeo } from './nifGeo';
import { attachViewportKeys } from './nifViewportKeys';
import { attachStroke, type ViewportStroke } from './nifViewportStroke';

export type ShapeMat = THREE.MeshStandardMaterial | THREE.MeshBasicMaterial;
export type PickVertex = (block: number, vertex: number) => void;
type Billboard = { mesh: THREE.Mesh; centroid: THREE.Vector3; world: THREE.Matrix4; mode?: number };
type Pickable = { mesh: THREE.Mesh; shape: NifShapeGeo };

export interface SceneRefs {
  sceneRef: RefObject<THREE.Scene | null>;
  matsRef: RefObject<ShapeMat[]>;
  radiusRef: RefObject<number>;
  keepViewRef: RefObject<boolean | undefined>;
  savedViewRef: RefObject<{ position: THREE.Vector3; target: THREE.Vector3 } | null>;
  paneActiveRef: RefObject<boolean>;
  setLoopActiveRef: RefObject<(active: boolean) => void>;
  pickRef: RefObject<PickVertex | undefined>;
  toggleWireframeRef: RefObject<() => void>;
  strokeRef?: RefObject<ViewportStroke | undefined>;
}

const COLLISION_COLOUR = 0x3ec7ff;

export function collisionGroup(geo: CollisionGeo): THREE.Group {
  const group = new THREE.Group();
  for (const body of geo.bodies) {
    for (const shape of body.shapes) {
      if (!shape.triangles.length) continue;
      const g = new THREE.BufferGeometry();
      g.setAttribute('position', new THREE.Float32BufferAttribute(
        placeCollisionPoints(shape.vertices, body.transform, body.bodyPlacement), 3));
      g.setIndex(shape.triangles);
      const fill = new THREE.MeshBasicMaterial({
        color: COLLISION_COLOUR, transparent: true, opacity: 0.25, depthWrite: false, side: THREE.DoubleSide,
      });
      const edges = new THREE.LineBasicMaterial({ color: COLLISION_COLOUR, transparent: true, opacity: 0.9 });
      group.add(new THREE.Mesh(g, fill), new THREE.LineSegments(new THREE.WireframeGeometry(g), edges));
    }
  }
  return group;
}

export function disposeCollisionGroup(group: THREE.Group) {
  group.traverse(obj => {
    const mesh = obj as THREE.Mesh;
    mesh.geometry?.dispose();
    (mesh.material as THREE.Material | undefined)?.dispose();
  });
}

export function highlightPoints(data: NifGeo, highlight: { block?: number; verts: readonly number[] }, radius: number) {
  const shape = data.shapes.find(s => s.block === highlight.block);
  if (!shape) return null;
  const pos: number[] = [];
  for (const i of highlight.verts) {
    if (i < 0 || 3 * i + 2 >= shape.verts.length) continue;
    pos.push(shape.verts[3 * i], shape.verts[3 * i + 1], shape.verts[3 * i + 2]);
  }
  if (!pos.length) return null;
  const g = new THREE.BufferGeometry();
  g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3));
  return new THREE.Points(g, new THREE.PointsMaterial({
    color: 0xff9800, size: radius * 0.02, sizeAttenuation: true, depthTest: false,
  }));
}

export function createStage(mount: HTMLDivElement) {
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
  const key = new THREE.DirectionalLight(0xffffff, 1.0); key.position.set(1, 1, 2); scene.add(key);
  const fill = new THREE.DirectionalLight(0xffffff, 0.35); fill.position.set(-1.5, -1, 0.5); scene.add(fill);
  return { scene, camera, renderer, controls };
}

function buildShapes(data: NifGeo, wireframe: boolean) {
  const group = new THREE.Group();
  const box = new THREE.Box3();
  const mats: ShapeMat[] = [];
  const geos: THREE.BufferGeometry[] = [];
  const pairs: { mat: ShapeMat; shape: NifShapeGeo; hasUV: boolean }[] = [];

  const billboards: Billboard[] = [];
  const boundsCorner = new THREE.Vector3();
  const pickables: Pickable[] = [];

  for (const shape of data.shapes) {
    if (!shape.verts.length || !shape.tris.length) continue;
    const g = new THREE.BufferGeometry();
    g.setAttribute('position', new THREE.Float32BufferAttribute(shape.verts, 3));
    const hasUV = shape.uvs.length > 0;
    if (hasUV) g.setAttribute('uv', new THREE.Float32BufferAttribute(shape.uvs, 2));
    g.setIndex(shape.tris);
    if (shape.normals.length === shape.verts.length)
      g.setAttribute('normal', new THREE.Float32BufferAttribute(shape.normals, 3));
    else
      g.computeVertexNormals();
    if (shape.billboard && shape.world?.length === 16) {
      const wm = shapeWorldMatrix(shape.world);
      for (let i = 0; i < shape.verts.length; i += 3) {
        boundsCorner.set(shape.verts[i], shape.verts[i + 1], shape.verts[i + 2]).applyMatrix4(wm);
        box.expandByPoint(boundsCorner);
      }
    } else {
      g.computeBoundingBox();
      if (g.boundingBox) box.union(g.boundingBox);
    }

    const mat: ShapeMat = shape.effectShader
      ? makeEffectMaterial(shape.effect, true)
      : plainShapeMaterial(wireframe);
    applyVertexColors(g, mat, shape.vertexColors);
    const mesh = new THREE.Mesh(g, mat);
    group.add(mesh);
    if (shape.billboard) {
      mesh.matrixAutoUpdate = false;
      mesh.frustumCulled = false;
      billboards.push({
        mesh, centroid: vertsCentroid(shape.verts), world: shapeWorldMatrix(shape.world), mode: shape.billboardMode,
      });
    }
    mats.push(mat);
    geos.push(g);
    pairs.push({ mat, shape, hasUV });
    pickables.push({ mesh, shape });
  }
  return { group, box, mats, geos, pairs, billboards, pickables };
}

type Stage = ReturnType<typeof createStage>;

function frameScene({ scene, camera, controls }: Stage, box: THREE.Box3, { radiusRef, keepViewRef, savedViewRef }: SceneRefs) {
  const size = box.getSize(new THREE.Vector3());
  const center = box.getCenter(new THREE.Vector3());
  const radius = Math.max(size.x, size.y, size.z, 1e-3);
  radiusRef.current = radius;

  const grid = new THREE.GridHelper(radius * 4, 24, 0x3a5a80, 0x2a2a30);
  grid.rotation.x = Math.PI / 2;
  grid.position.set(center.x, center.y, box.min.z);
  scene.add(grid);
  const axes = new THREE.AxesHelper(radius * 1.2);
  axes.position.copy(center);
  scene.add(axes);

  controls.target.copy(center);
  camera.near = radius / 200;
  camera.far = radius * 200;
  camera.position.set(center.x + radius * 1.9, center.y - radius * 2.3, center.z + radius * 1.5);
  camera.updateProjectionMatrix();
  const home = { position: camera.position.clone(), target: center.clone() };
  if (keepViewRef.current && savedViewRef.current) {
    camera.position.copy(savedViewRef.current.position);
    controls.target.copy(savedViewRef.current.target);
  }
  controls.update();

  return { grid, axes, home };
}

function pickedVertex(shape: NifShapeGeo, hit: THREE.Intersection) {
  const verts = shape.verts;
  const face = hit.face;
  const corners = face ? [face.a, face.b, face.c] : [];
  let best = -1;
  let bestD = Infinity;
  for (const v of corners) {
    if (v < 0 || 3 * v + 2 >= verts.length) continue;
    const d = (verts[3 * v] - hit.point.x) ** 2 + (verts[3 * v + 1] - hit.point.y) ** 2 + (verts[3 * v + 2] - hit.point.z) ** 2;
    if (d < bestD) { bestD = d; best = v; }
  }
  return best;
}

function vertexHit({ camera, renderer }: Stage, pickables: Pickable[]) {
  const raycaster = new THREE.Raycaster();
  return (clientX: number, clientY: number): [number, number] | null => {
    const rect = renderer.domElement.getBoundingClientRect();
    if (!rect.width || !rect.height) return null;
    raycaster.setFromCamera(new THREE.Vector2(((clientX - rect.left) / rect.width) * 2 - 1,
      -((clientY - rect.top) / rect.height) * 2 + 1), camera);
    const hits = raycaster.intersectObjects(pickables.map(p => p.mesh), false);
    if (!hits.length) return null;
    const hit = hits[0];
    const target = pickables.find(p => p.mesh === hit.object);
    if (!target || target.shape.block === undefined) return null;
    const best = pickedVertex(target.shape, hit);
    return best >= 0 ? [target.shape.block, best] : null;
  };
}

function attachPicking({ renderer }: Stage, hitAt: ReturnType<typeof vertexHit>, { pickRef, strokeRef }: SceneRefs) {
  const downAt = new THREE.Vector2(-1e9, -1e9);
  let pressed = false;
  let moved = false;
  const onDown = (e: PointerEvent) => {
    downAt.set(e.clientX, e.clientY);
    pressed = true;
    moved = false;
  };
  const onMove = (e: PointerEvent) => {
    if (pressed && Math.hypot(e.clientX - downAt.x, e.clientY - downAt.y) > 4) moved = true;
  };
  const onUp = () => { pressed = false; };
  const onPick = (e: MouseEvent) => {
    const dragged = moved;
    pressed = false;
    moved = false;
    if (!pickRef.current || strokeRef?.current?.mode === 'paint') return;
    if (dragged || Math.hypot(e.clientX - downAt.x, e.clientY - downAt.y) > 4) return;
    const found = hitAt(e.clientX, e.clientY);
    if (found) pickRef.current(...found);
  };
  renderer.domElement.addEventListener('pointerdown', onDown);
  window.addEventListener('pointermove', onMove);
  window.addEventListener('pointerup', onUp);
  window.addEventListener('pointercancel', onUp);
  renderer.domElement.addEventListener('click', onPick);
  return () => {
    renderer.domElement.removeEventListener('pointerdown', onDown);
    window.removeEventListener('pointermove', onMove);
    window.removeEventListener('pointerup', onUp);
    window.removeEventListener('pointercancel', onUp);
    renderer.domElement.removeEventListener('click', onPick);
  };
}

export function mountNifScene(
  mount: HTMLDivElement,
  data: NifGeo,
  { wireframe, textured, loadTexture }: { wireframe: boolean; textured: boolean; loadTexture?: (relPath: string, reconstructZ?: boolean) => Promise<string> },
  refs: SceneRefs,
) {
  let cancelled = false;
  const stage = createStage(mount);
  const { scene, camera, renderer, controls } = stage;
  const { sceneRef, matsRef, keepViewRef, savedViewRef, paneActiveRef, setLoopActiveRef, strokeRef, toggleWireframeRef } = refs;
  sceneRef.current = scene;

  const { group, box, mats, geos, pairs, billboards, pickables } = buildShapes(data, wireframe);
  const texes: THREE.Texture[] = [];
  scene.add(group);
  matsRef.current = mats;

  if (textured && loadTexture) applyShapeTextures(pairs, loadTexture, () => cancelled, texes);

  const { grid, axes, home } = frameScene(stage, box, refs);

  let raf = 0;
  const animate = () => {
    if (cancelled || !paneActiveRef.current) { raf = 0; return; }
    controls.update();
    for (const b of billboards) billboardMatrix(b.mesh.matrix, b.world, b.centroid, camera, b.mode);
    renderer.render(scene, camera);
    raf = requestAnimationFrame(animate);
  };
  setLoopActiveRef.current = active => {
    if (!active) {
      if (raf) { cancelAnimationFrame(raf); raf = 0; }
    } else if (!cancelled && !raf) {
      animate();
    }
  };
  if (paneActiveRef.current) animate();

  const hitAt = vertexHit(stage, pickables);
  const detachPicking = attachPicking(stage, hitAt, refs);
  const detachStroke = attachStroke(mount, camera, controls, renderer.domElement, strokeRef, hitAt);
  const detachKeys = attachViewportKeys(mount, camera, controls, home, () => toggleWireframeRef.current());

  const onResize = () => {
    if (!mount) return;
    const w = mount.clientWidth || 600, h = mount.clientHeight || 400;
    camera.aspect = w / h; camera.updateProjectionMatrix(); renderer.setSize(w, h);
  };
  const ro = new ResizeObserver(onResize);
  ro.observe(mount);

  return () => {
    cancelled = true;
    if (keepViewRef.current) savedViewRef.current = { position: camera.position.clone(), target: controls.target.clone() };
    setLoopActiveRef.current = () => {};
    cancelAnimationFrame(raf);
    detachPicking();
    detachStroke();
    detachKeys();
    ro.disconnect();
    controls.dispose();
    grid.dispose();
    axes.dispose();
    geos.forEach(g => g.dispose());
    mats.forEach(m => m.dispose());
    texes.forEach(t => t.dispose());
    renderer.dispose();
    if (renderer.domElement.parentElement === mount) mount.removeChild(renderer.domElement);
    matsRef.current = [];
    sceneRef.current = null;
  };
}
