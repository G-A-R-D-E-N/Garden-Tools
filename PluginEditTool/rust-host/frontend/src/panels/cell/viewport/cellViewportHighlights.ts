import * as THREE from 'three';
import { applySelection, type CellPlacedReference } from './cellViewportScene';
import type { ViewportRefs } from './useCellViewportRefs';

const SELECTION_COLOUR = 0x59d0ff;

function highlightLines(geometry: THREE.BufferGeometry, material: THREE.Material | THREE.Material[]): THREE.LineSegments {
  const lines = new THREE.LineSegments(geometry, material);
  lines.matrixAutoUpdate = false;
  lines.visible = false;
  lines.renderOrder = 999;
  return lines;
}

export function createSelectionHighlight(scene: THREE.Scene, disposables: { dispose: () => void }[]): THREE.LineSegments {
  const geometry = new THREE.EdgesGeometry(new THREE.BoxGeometry(1, 1, 1));
  const material = new THREE.LineBasicMaterial({ color: SELECTION_COLOUR, depthTest: false, transparent: true });
  const highlight = highlightLines(geometry, material);
  scene.add(highlight);
  disposables.push(geometry, material);
  return highlight;
}

type HighlightTargets = {
  highlight: THREE.LineSegments;
  refByKey: Map<string, CellPlacedReference>;
  modelBBox: Map<string, THREE.Box3>;
  scolBBox: Map<string, THREE.Box3>;
  worldCenter: THREE.Vector3;
};

export function createSelectionSync(
  scene: THREE.Scene,
  { highlight, refByKey, modelBBox, scolBBox, worldCenter }: HighlightTargets,
  { selectedKeyRef, selectedKeysRef, onTransformEndRef, onMoveEndRef }: ViewportRefs,
) {
  const extraHighlights: THREE.LineSegments[] = [];
  const selectionKeys = (): string[] => {
    const primary = selectedKeyRef.current ?? null;
    const set = selectedKeysRef.current;
    const keys = set && set.size > 0 ? [...set].filter(k => refByKey.has(k)) : [];
    if (primary && refByKey.has(primary) && !keys.includes(primary)) return [primary];
    return keys.length > 0 ? keys : (primary && refByKey.has(primary) ? [primary] : []);
  };
  const syncHighlights = (poses?: ReadonlyMap<string, CellPlacedReference>) => {
    const source = poses ? new Map([...refByKey, ...poses]) : refByKey;
    const primary = selectedKeyRef.current ?? null;
    applySelection(highlight, modelBBox, source, primary, worldCenter, scolBBox);
    const extras = selectionKeys().filter(k => k !== primary);
    while (extraHighlights.length < extras.length) {
      const extra = highlightLines(highlight.geometry, highlight.material);
      scene.add(extra);
      extraHighlights.push(extra);
    }
    extraHighlights.forEach((h, i) => applySelection(h, modelBBox, source, extras[i] ?? null, worldCenter, scolBBox));
  };
  const commitTransforms = (refs: CellPlacedReference[]) => {
    if (refs.length === 0) return;
    if (onTransformEndRef.current) onTransformEndRef.current(refs);
    else for (const r of refs) onMoveEndRef.current?.(r);
  };
  return { selectionKeys, syncHighlights, commitTransforms };
}

export type SelectionSync = ReturnType<typeof createSelectionSync>;
