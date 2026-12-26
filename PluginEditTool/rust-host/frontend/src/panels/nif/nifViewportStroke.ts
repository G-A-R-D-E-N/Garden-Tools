import type { RefObject } from 'react';
import * as THREE from 'three';
import type { OrbitControls } from 'three/addons/controls/OrbitControls.js';

export interface StrokeView { matrix: number[]; eye: [number, number, number]; points: [number, number][]; }
export interface ViewportStroke {
  mode: 'paint' | 'box' | 'lasso';
  onPaint: (hits: [number, number][]) => void;
  onArea: (view: StrokeView) => void;
}

type Hit = (clientX: number, clientY: number) => [number, number] | null;

const SVG = 'http://www.w3.org/2000/svg';

export function boxCorners(a: [number, number], b: [number, number]): [number, number][] {
  return [a, [b[0], a[1]], b, [a[0], b[1]]];
}

function createOutline(mount: HTMLElement) {
  const svg = document.createElementNS(SVG, 'svg');
  svg.setAttribute('style', 'position:absolute;inset:0;width:100%;height:100%;pointer-events:none');
  const shape = document.createElementNS(SVG, 'polygon');
  shape.setAttribute('fill', 'rgba(255,152,0,0.15)');
  shape.setAttribute('stroke', '#ff9800');
  svg.appendChild(shape);
  return {
    show: (points: [number, number][]) => {
      if (!svg.parentElement) mount.appendChild(svg);
      shape.setAttribute('points', points.map(p => p.join(',')).join(' '));
    },
    hide: () => { svg.remove(); },
  };
}

export function attachStroke(
  mount: HTMLElement, camera: THREE.PerspectiveCamera, controls: OrbitControls, canvas: HTMLCanvasElement,
  strokeRef: RefObject<ViewportStroke | undefined> | undefined, hit: Hit,
) {
  const outline = createOutline(mount);
  let path: [number, number][] = [];
  let painted: [number, number][] = [];
  let mode: ViewportStroke['mode'] | null = null;
  let rightRotates = false;

  const local = (e: PointerEvent): [number, number] => {
    const rect = canvas.getBoundingClientRect();
    return [e.clientX - rect.left, e.clientY - rect.top];
  };
  const paint = (e: PointerEvent) => {
    const found = hit(e.clientX, e.clientY);
    if (found) painted.push(found);
  };
  const outlinePoints = () => mode === 'box' ? boxCorners(path[0], path[path.length - 1]) : path;

  const onMove = (e: PointerEvent) => {
    if (!mode) return;
    if (mode === 'paint') { paint(e); return; }
    path.push(local(e));
    outline.show(outlinePoints());
  };
  const stop = () => {
    mode = null;
    controls.enabled = true;
    outline.hide();
    window.removeEventListener('pointermove', onMove);
    window.removeEventListener('pointerup', onUp);
    window.removeEventListener('pointercancel', onCancel);
  };
  const onCancel = () => {
    path = [];
    painted = [];
    stop();
  };
  const onUp = (e: PointerEvent) => {
    const stroke = strokeRef?.current;
    const done = mode;
    if (!stroke || !done) { stop(); return; }
    if (done === 'paint') {
      stop();
      if (painted.length) stroke.onPaint(painted);
      return;
    }
    path.push(local(e));
    const points = outlinePoints();
    const [first, last] = [path[0], path[path.length - 1]];
    stop();
    const rect = canvas.getBoundingClientRect();
    const moved = done === 'box' ? Math.abs(last[0] - first[0]) > 4 && Math.abs(last[1] - first[1]) > 4 : points.length > 2;
    if (!moved || !rect.width || !rect.height) return;
    camera.updateMatrixWorld();
    stroke.onArea({
      // Radicle reads the matrix row by row; three.js stores it column by column.
      matrix: new THREE.Matrix4().multiplyMatrices(camera.projectionMatrix, camera.matrixWorldInverse).transpose().toArray(),
      eye: [camera.position.x, camera.position.y, camera.position.z],
      points: points.map(([x, y]) => [(x / rect.width) * 2 - 1, 1 - (y / rect.height) * 2]),
    });
  };
  const onDown = (e: PointerEvent) => {
    const stroke = strokeRef?.current;
    if (rightRotates !== !!stroke) {
      rightRotates = !!stroke;
      controls.mouseButtons.RIGHT = rightRotates ? THREE.MOUSE.ROTATE : THREE.MOUSE.PAN;
    }
    if (!stroke || e.button !== 0) return;
    mode = stroke.mode;
    // Constraint: a capture listener on the parent, so OrbitControls sees itself disabled before its own handler runs.
    controls.enabled = false;
    path = [local(e)];
    painted = [];
    if (mode === 'paint') paint(e);
    window.addEventListener('pointermove', onMove);
    window.addEventListener('pointerup', onUp);
    window.addEventListener('pointercancel', onCancel);
  };

  mount.addEventListener('pointerdown', onDown, true);
  return () => {
    stop();
    mount.removeEventListener('pointerdown', onDown, true);
  };
}
