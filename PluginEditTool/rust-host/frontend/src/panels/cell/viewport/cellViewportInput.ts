import * as THREE from 'three';
import type { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import type { TransformControls } from 'three/addons/controls/TransformControls.js';
import { cellEditKey } from '../../../util/cellEditKeys';
import {
  isMarqueeDrag,
  marqueeRect,
  mergeSelection,
  pointsInRect,
  primaryOf,
  type ScreenPoint,
} from '../../../util/cellMarquee';
import {
  axisKeyOf,
  cellViewKey,
  cellVisibilityKey,
  type AxisKey,
  type CellViewAction,
  type GizmoMode,
} from '../../../util/cellViewKeys';
import type { GhostController } from '../../../util/ghostMesh';

export interface MarqueeContext {
  mount: HTMLDivElement;
  controls: OrbitControls;
  transformControls: TransformControls;
  isSpaceHeld: () => boolean;
  onSelectManyRef: { current?: (keys: string[], primaryKey: string | null) => void };
  selectedKeyRef: { current?: string | null };
  selectionKeys: () => string[];
  refScreenPoints: () => ScreenPoint[];
}

export function attachMarqueeSelection(ctx: MarqueeContext): () => void {
  let marquee: { x: number; y: number; add: boolean; box: HTMLDivElement } | null = null;
  const endMarquee = () => {
    if (!marquee) return;
    marquee.box.remove();
    marquee = null;
    ctx.controls.enabled = true;
  };
  const onMarqueeDown = (e: PointerEvent) => {
    if (e.button !== 0 || !e.shiftKey || ctx.isSpaceHeld() || ctx.transformControls.axis !== null || !ctx.onSelectManyRef.current) return;
    ctx.controls.enabled = false;
    const box = document.createElement('div');
    box.className = 'cell-marquee';
    box.style.display = 'none';
    document.body.appendChild(box);
    marquee = { x: e.clientX, y: e.clientY, add: e.ctrlKey || e.metaKey, box };
  };
  const onMarqueeMove = (e: PointerEvent) => {
    if (!marquee) return;
    const rect = marqueeRect(marquee.x, marquee.y, e.clientX, e.clientY);
    const show = isMarqueeDrag(marquee.x, marquee.y, e.clientX, e.clientY);
    marquee.box.style.display = show ? 'block' : 'none';
    marquee.box.style.left = `${rect.x0}px`;
    marquee.box.style.top = `${rect.y0}px`;
    marquee.box.style.width = `${rect.x1 - rect.x0}px`;
    marquee.box.style.height = `${rect.y1 - rect.y0}px`;
  };
  const onMarqueeUp = (e: PointerEvent) => {
    const m = marquee;
    if (!m) return;
    endMarquee();
    if (!isMarqueeDrag(m.x, m.y, e.clientX, e.clientY)) return;
    const hits = pointsInRect(ctx.refScreenPoints(), marqueeRect(m.x, m.y, e.clientX, e.clientY));
    const next = mergeSelection(ctx.selectionKeys(), hits, m.add ? 'add' : 'replace');
    ctx.onSelectManyRef.current?.(next, primaryOf(next, hits.length > 0 ? hits[hits.length - 1] : ctx.selectedKeyRef.current ?? null));
  };
  ctx.mount.addEventListener('pointerdown', onMarqueeDown, true);
  window.addEventListener('pointermove', onMarqueeMove);
  window.addEventListener('pointerup', onMarqueeUp);
  window.addEventListener('pointercancel', endMarquee);
  return () => {
    ctx.mount.removeEventListener('pointerdown', onMarqueeDown, true);
    window.removeEventListener('pointermove', onMarqueeMove);
    window.removeEventListener('pointerup', onMarqueeUp);
    window.removeEventListener('pointercancel', endMarquee);
    endMarquee();
  };
}

export interface ViewportKeysContext {
  paneActiveRef: { current: boolean };
  ghost: GhostController;
  controls: OrbitControls;
  heldAxes: Set<AxisKey>;
  setSpaceHeld: (held: boolean) => void;
  isSpaceHeld: () => boolean;
  applyTools: () => void;
  applyMode: (mode: GizmoMode) => void;
  runViewAction: (action: CellViewAction) => void;
  onDeleteSelectedRef: { current?: () => void };
  onDuplicateSelectedRef: { current?: () => void };
  onUnhideAllRef: { current?: () => void };
  onHideSelectedRef: { current?: () => void };
  onSelectRef: { current?: (ref: null) => void };
  onToggleMarkersRef: { current?: () => void };
  selectedKeyRef: { current?: string | null };
  focusOn: (key: string | null) => void;
  topDownOn: (key: string | null) => void;
}

function isTextEntry(target: HTMLElement | null): boolean {
  const tag = target?.tagName;
  return tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT' || !!target?.isContentEditable;
}

function handleEditKey(ctx: ViewportKeysContext, e: KeyboardEvent): boolean {
  const editKey = cellEditKey(e);
  if (!editKey) return false;
  e.preventDefault();
  if (e.repeat) return true;
  if (editKey === 'delete') ctx.onDeleteSelectedRef.current?.();
  else ctx.onDuplicateSelectedRef.current?.();
  return true;
}

function handleSpaceKey(ctx: ViewportKeysContext, e: KeyboardEvent): boolean {
  if (e.key !== ' ' || e.ctrlKey || e.altKey || e.metaKey) return false;
  if ((e.target as HTMLElement | null)?.tagName === 'BUTTON') return true;
  e.preventDefault();
  if (!ctx.isSpaceHeld()) { ctx.setSpaceHeld(true); ctx.controls.mouseButtons.LEFT = THREE.MOUSE.PAN; }
  return true;
}

function handleAxisKey(ctx: ViewportKeysContext, e: KeyboardEvent): boolean {
  const axis = axisKeyOf(e);
  if (!axis) return false;
  e.preventDefault();
  if (!ctx.heldAxes.has(axis)) { ctx.heldAxes.add(axis); ctx.applyTools(); }
  return true;
}

function handleViewActionKey(ctx: ViewportKeysContext, e: KeyboardEvent): boolean {
  const action = cellViewKey(e);
  if (!action) return false;
  e.preventDefault();
  if (!e.repeat) ctx.runViewAction(action);
  return true;
}

function handleShortcutKey(ctx: ViewportKeysContext, e: KeyboardEvent): void {
  const k = e.key.toLowerCase();
  const plain = !e.ctrlKey && !e.altKey;
  const visibility = cellVisibilityKey(e);
  if (visibility === 'unhide') { ctx.onUnhideAllRef.current?.(); e.preventDefault(); }
  else if (visibility === 'hide') { ctx.onHideSelectedRef.current?.(); e.preventDefault(); }
  else if (k === 'd' && plain && !e.shiftKey) { ctx.onSelectRef.current?.(null); e.preventDefault(); }
  else if (k === 'f' && e.shiftKey) { ctx.focusOn(ctx.selectedKeyRef.current ?? null); e.preventDefault(); }
  else if (k === 't' && plain && !e.shiftKey) { ctx.topDownOn(ctx.selectedKeyRef.current ?? null); e.preventDefault(); }
  else if (k === 'm' && plain) { ctx.onToggleMarkersRef.current?.(); e.preventDefault(); }
  else if (k === 'g' && plain) { ctx.applyMode('translate'); e.preventDefault(); }
  else if (k === 'r' && plain) { ctx.applyMode('rotate'); e.preventDefault(); }
}

export function attachViewportKeys(ctx: ViewportKeysContext): () => void {
  const onKeyDown = (e: KeyboardEvent) => {
    if (!ctx.paneActiveRef.current) return;
    if (isTextEntry(e.target as HTMLElement | null)) return;
    if (e.key === 'Escape' && ctx.ghost.visible) { ctx.ghost.hide(); e.preventDefault(); return; }
    if (handleEditKey(ctx, e)) return;
    if (handleSpaceKey(ctx, e)) return;
    if (handleAxisKey(ctx, e)) return;
    if (handleViewActionKey(ctx, e)) return;
    handleShortcutKey(ctx, e);
  };
  const releaseHeld = () => {
    if (ctx.isSpaceHeld()) { ctx.setSpaceHeld(false); ctx.controls.mouseButtons.LEFT = THREE.MOUSE.ROTATE; }
    if (ctx.heldAxes.size > 0) { ctx.heldAxes.clear(); ctx.applyTools(); }
  };
  const onKeyUp = (e: KeyboardEvent) => {
    if (e.key === ' ') {
      if (ctx.isSpaceHeld()) e.preventDefault();
      ctx.setSpaceHeld(false);
      ctx.controls.mouseButtons.LEFT = THREE.MOUSE.ROTATE;
      return;
    }
    const k = e.key.toLowerCase();
    if ((k === 'x' || k === 'y' || k === 'z') && ctx.heldAxes.delete(k)) ctx.applyTools();
  };
  window.addEventListener('keydown', onKeyDown);
  window.addEventListener('keyup', onKeyUp);
  window.addEventListener('blur', releaseHeld);
  return () => {
    window.removeEventListener('keydown', onKeyDown);
    window.removeEventListener('keyup', onKeyUp);
    window.removeEventListener('blur', releaseHeld);
  };
}
