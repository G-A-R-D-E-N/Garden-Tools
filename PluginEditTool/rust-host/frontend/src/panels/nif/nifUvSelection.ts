import { resolvePivot, transformSel, type UvBox, type UvPoint, type UvView } from '../../util/uvMath';
import { boxVerts, invert, linked, pickEdge, pickFace, selectedTris, visibleVerts } from '../../util/uvOps';
import { DEFAULT_XF, FLIP_PIVOT, gestureXf, nearestOf, PICK_PX } from './nifUvModel';
import type { UvDerived, UvState } from './useUvState';
import type { UvCanvas } from './useUvEffects';
import type { UvEdits } from './nifUvEdits';

export type UvSelection = ReturnType<typeof uvSelection>;
export type UvTransforms = ReturnType<typeof uvTransforms>;

function pickOps(s: UvState, d: UvDerived, ids: number[]) {
  const { uvs, sel, setSel, hidden, selectMode } = s;
  const { tris, vis } = d;
  const nearestVert = (p: UvPoint, v: UvView) => nearestOf(uvs, vis, p.u, p.v, PICK_PX / v.scale);
  const islandOf = (i: number) => linked(ids, new Set([i])).filter(k => vis.has(k));
  const applyPick = (verts: number[], toggle: boolean) => {
    if (!toggle) { setSel(new Set(verts)); return; }
    const allIn = verts.every(i => sel.has(i));
    const next = new Set(sel);
    for (const i of verts) { if (allIn) next.delete(i); else next.add(i); }
    setSel(next);
  };
  const pickVerts = (p: UvPoint, v: UvView): number[] => {
    const d = PICK_PX / v.scale;
    if (selectMode === 'edge') return pickEdge(uvs, tris, hidden, p.u, p.v, d) ?? [];
    if (selectMode === 'face') return pickFace(uvs, tris, hidden, p.u, p.v) ?? [];
    const i = nearestVert(p, v);
    if (selectMode === 'vertex') return i >= 0 ? [i] : [];
    const seed = i >= 0 ? i : pickFace(uvs, tris, hidden, p.u, p.v)?.[0];
    return seed === undefined ? [] : islandOf(seed);
  };
  const boxSelect = (a: UvPoint, b: UvPoint, add: boolean) => {
    const r: UvBox = { minU: Math.min(a.u, b.u), minV: Math.min(a.v, b.v), maxU: Math.max(a.u, b.u), maxV: Math.max(a.v, b.v) };
    const hit = boxVerts(uvs, tris, hidden, r, selectMode === 'island' ? 'vertex' : selectMode);
    const verts = selectMode === 'island' ? linked(ids, new Set(hit)) : hit;
    const next = new Set<number>(add ? sel : undefined);
    for (const i of verts) if (vis.has(i)) next.add(i);
    setSel(next);
  };
  return { nearestVert, islandOf, applyPick, pickVerts, boxSelect };
}

function selectionCommands(s: UvState, d: UvDerived, ids: number[]) {
  const { sel, setSel, hidden, setHidden } = s;
  const { tris, vc, vis } = d;
  const hideSel = () => {
    const faces = selectedTris(tris, vc, sel, hidden);
    if (!faces.length) return;
    const nextHidden = new Set([...hidden, ...faces]);
    const nextVis = visibleVerts(vc, tris, nextHidden);
    setHidden(nextHidden);
    setSel(new Set([...sel].filter(i => nextVis.has(i))));
  };
  const linkSel = () => setSel(new Set(linked(ids, sel).filter(i => vis.has(i))));
  const invertSel = () => setSel(invert(vis, sel));
  return { hideSel, linkSel, invertSel };
}

export function uvSelection(s: UvState, d: UvDerived, ids: number[]) {
  return { ...pickOps(s, d, ids), ...selectionCommands(s, d, ids) };
}

export function uvTransforms(s: UvState, edits: UvEdits, { canvasRef, hoverRef }: UvCanvas) {
  const { saving, sel, uvs, pivotMode, modal, setModal, xf, setXf, lock } = s;
  const { applyUvs } = edits;
  const startGesture = (kind: 'G' | 'S' | 'R') => {
    if (saving || !sel.size) return;
    const pivot = resolvePivot(uvs, sel, pivotMode);
    const origin = hoverRef.current ?? pivot;
    setModal({ kind, start: uvs, sel, pivot, origin, pointer: origin, axis: null });
    canvasRef.current?.focus();
  };
  const commitModal = () => {
    if (!modal) return;
    const next = transformSel(modal.start, modal.sel, gestureXf(modal, modal.pointer));
    if (next.some((x, i) => x !== modal.start[i])) applyUvs(() => next);
    setModal(null);
  };
  const flip = (axis: 'u' | 'v') => applyUvs(u => transformSel(u, sel, {
    tx: 0, ty: 0, sx: axis === 'u' ? -1 : 1, sy: axis === 'v' ? -1 : 1, rotRad: 0, pivot: FLIP_PIVOT,
  }));
  const applyNumeric = () => {
    applyUvs(u => transformSel(u, sel, {
      tx: xf.du, ty: xf.dv, sx: xf.sx, sy: xf.sy, rotRad: (xf.deg * Math.PI) / 180, pivot: resolvePivot(u, sel, pivotMode),
    }));
    setXf(DEFAULT_XF);
  };
  const setScale = (axis: 'sx' | 'sy', val: number) =>
    setXf(x => (lock ? { ...x, sx: val, sy: val } : { ...x, [axis]: val }));
  const mirror = (axis: 'u' | 'v') => applyUvs(u => transformSel(u, sel, {
    tx: 0, ty: 0, sx: axis === 'u' ? -1 : 1, sy: axis === 'v' ? -1 : 1, rotRad: 0, pivot: resolvePivot(u, sel, pivotMode),
  }));

  return { startGesture, commitModal, flip, applyNumeric, setScale, mirror };
}
