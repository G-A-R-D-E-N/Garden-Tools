import { useRef, type KeyboardEvent, type MouseEvent, type WheelEvent } from 'react';
import type { UvPoint, UvView } from '../../util/uvMath';
import { MODES, type Gesture, type Press } from './nifUvModel';
import type { UvDerived, UvState } from './useUvState';
import type { UvCanvas } from './useUvEffects';
import type { UvEdits } from './nifUvEdits';
import type { UvSelection, UvTransforms } from './nifUvSelection';

const local = (e: MouseEvent<HTMLCanvasElement>) => {
  const r = e.currentTarget.getBoundingClientRect();
  return { x: e.clientX - r.left, y: e.clientY - r.top };
};
const toUv = (x: number, y: number, v: UvView): UvPoint => ({ u: (x - v.px) / v.scale, v: (y - v.py) / v.scale });

export function useUvPointer(s: UvState, { viewOf, hoverRef }: UvCanvas, picks: UvSelection, commitModal: () => void) {
  const { saving, modal, setModal, setView, setBox, setSel } = s;
  const { applyPick, pickVerts, boxSelect } = picks;
  const pressRef = useRef<Press | null>(null);
  const panRef = useRef<{ x: number; y: number; view: UvView } | null>(null);

  const onMouseDown = (e: MouseEvent<HTMLCanvasElement>) => {
    if (saving) return;
    const { x, y } = local(e);
    if (e.button === 1) { e.preventDefault(); panRef.current = { x, y, view: viewOf() }; return; }
    if (e.button !== 0) return;
    if (modal) { commitModal(); return; }
    const v = viewOf();
    pressRef.current = { x, y, hits: pickVerts(toUv(x, y, v), v), shift: e.shiftKey, moved: false };
  };
  const onMouseMove = (e: MouseEvent<HTMLCanvasElement>) => {
    if (saving) return;
    const { x, y } = local(e);
    const p = toUv(x, y, viewOf());
    hoverRef.current = p;
    if (modal) setModal({ ...modal, pointer: p });
    const pan = panRef.current;
    if (pan) setView({ scale: pan.view.scale, px: pan.view.px + x - pan.x, py: pan.view.py + y - pan.y });
    const press = pressRef.current;
    if (!press) return;
    if (Math.hypot(x - press.x, y - press.y) > 3) press.moved = true;
    if (press.moved) setBox({ x0: press.x, y0: press.y, x1: x, y1: y });
  };
  const onMouseUp = (e: MouseEvent<HTMLCanvasElement>) => {
    if (e.button === 1) { panRef.current = null; return; }
    const press = pressRef.current;
    pressRef.current = null;
    if (saving || e.button !== 0 || !press) return;
    setBox(null);
    const { x, y } = local(e);
    if (!press.moved) {
      if (press.hits.length) applyPick(press.hits, press.shift);
      else if (!press.shift) setSel(new Set<number>());
    } else {
      const v = viewOf();
      boxSelect(toUv(press.x, press.y, v), toUv(x, y, v), press.shift);
    }
  };
  const onMouseLeave = () => { panRef.current = null; pressRef.current = null; hoverRef.current = null; setBox(null); };
  const onWheel = (e: WheelEvent<HTMLCanvasElement>) => {
    if (saving) return;
    const { x, y } = local(e);
    const v = viewOf();
    const scale = Math.min(Math.max(v.scale * Math.exp(-e.deltaY * 0.0015), 2), 1e6);
    const k = scale / v.scale;
    setView({ scale, px: x - (x - v.px) * k, py: y - (y - v.py) * k });
  };

  return { onMouseDown, onMouseMove, onMouseUp, onMouseLeave, onWheel };
}

export interface UvKeyContext {
  s: UvState;
  d: UvDerived;
  canvas: UvCanvas;
  edits: UvEdits;
  picks: UvSelection;
  transforms: UvTransforms;
}

function modKey(e: KeyboardEvent<HTMLCanvasElement>, k: string, { s, edits, picks }: UvKeyContext) {
  const { modal, setModal } = s;
  if (modal && k === 'z' && !e.shiftKey) { e.preventDefault(); setModal(null); return; }
  const plain = !modal && !e.shiftKey && !e.altKey;
  const action = k === 'y' || (k === 'z' && e.shiftKey) ? edits.redo
    : k === 'z' ? edits.undo
    : plain && k === 'i' ? picks.invertSel
    : plain && k === 'l' ? picks.linkSel
    : undefined;
  if (action) { e.preventDefault(); action(); }
}

function modalKey(k: string, modal: Gesture, { s, transforms }: UvKeyContext) {
  const { setModal } = s;
  if (k === 'enter') transforms.commitModal();
  else if (k === 'escape') setModal(null);
  else if ((k === 'x' || k === 'y') && modal.kind !== 'R') setModal({ ...modal, axis: modal.axis === k ? null : k });
}

function plainKey(e: KeyboardEvent<HTMLCanvasElement>, k: string, { s, d, canvas, picks, transforms }: UvKeyContext) {
  const { setSel, setHidden, setSelectMode } = s;
  const { vis } = d;
  const { viewOf, frameAll, hoverRef } = canvas;
  const { hideSel, nearestVert, applyPick, islandOf } = picks;
  const { startGesture } = transforms;
  const h = hoverRef.current;
  if (k === 'a') setSel(e.altKey ? new Set<number>() : new Set(vis));
  else if (k === 'h') { if (e.altKey) setHidden(new Set<number>()); else hideSel(); }
  else if (k === 'l' && h) {
    const hit = nearestVert(h, viewOf());
    if (hit >= 0) applyPick(islandOf(hit), e.shiftKey);
  }
  else if (/^[1-4]$/.test(k)) setSelectMode(MODES[Number(k) - 1]);
  else if (k === 'g' || k === 's' || k === 'r') startGesture(k === 'g' ? 'G' : k === 's' ? 'S' : 'R');
  else if (k === 'home' || k === 'f') frameAll();
}

export function uvKeys(ctx: UvKeyContext) {
  return (e: KeyboardEvent<HTMLCanvasElement>) => {
    const { saving, modal } = ctx.s;
    if (saving) return;
    const k = e.key.toLowerCase();
    if (e.ctrlKey || e.metaKey) modKey(e, k, ctx);
    else if (modal) modalKey(k, modal, ctx);
    else plainKey(e, k, ctx);
  };
}
