import type { MutableRefObject, PointerEvent as ReactPointerEvent } from 'react';
import type { BpDocument, BpNode, BpNodeDef, BpPinDef } from './graphModel';
import { canConnect, nodeBounds, pinAnchor, pinKey, wirePath } from './graphModel';
import type { BpSelection, GraphAction } from './graphReducer';
import type { CanvasViewport } from './canvasViewport';

const CLICK_SLOP = 4;

export type DragOffsets = Map<string, { dx: number; dy: number }>;
export type ConnectState = { node: string; pin: string; compatible: Set<string> };

function trackPointer(
  element: HTMLElement,
  onMove: (event: PointerEvent) => void,
  onEnd: (up: PointerEvent | null) => void,
) {
  const stop = () => {
    element.removeEventListener('pointermove', onMove);
    element.removeEventListener('pointerup', onUp);
    element.removeEventListener('pointercancel', onCancel);
  };
  const onUp = (up: PointerEvent) => { stop(); onEnd(up); };
  const onCancel = () => { stop(); onEnd(null); };

  element.addEventListener('pointermove', onMove);
  element.addEventListener('pointerup', onUp);
  element.addEventListener('pointercancel', onCancel);
}

function drawMarquee(
  box: HTMLDivElement,
  canvas: HTMLDivElement,
  start: { x: number; y: number },
  move: PointerEvent,
  startWorld: { x: number; y: number },
  now: { x: number; y: number },
) {
  box.style.display = 'block';
  box.style.left = `${Math.min(start.x, move.clientX) - canvas.getBoundingClientRect().left}px`;
  box.style.top = `${Math.min(start.y, move.clientY) - canvas.getBoundingClientRect().top}px`;
  box.style.width = `${Math.abs(move.clientX - start.x)}px`;
  box.style.height = `${Math.abs(move.clientY - start.y)}px`;
  box.dataset.x1 = String(Math.min(startWorld.x, now.x));
  box.dataset.y1 = String(Math.min(startWorld.y, now.y));
  box.dataset.x2 = String(Math.max(startWorld.x, now.x));
  box.dataset.y2 = String(Math.max(startWorld.y, now.y));
}

function nodesInBox(box: HTMLDivElement, doc: BpDocument, defs: Record<string, BpNodeDef>) {
  const x1 = Number(box.dataset.x1 ?? 0);
  const y1 = Number(box.dataset.y1 ?? 0);
  const x2 = Number(box.dataset.x2 ?? 0);
  const y2 = Number(box.dataset.y2 ?? 0);
  return doc.nodes
    .filter((n) => {
      const b = nodeBounds(n, defs[n.def]);
      return b.x < x2 && b.x + b.w > x1 && b.y < y2 && b.y + b.h > y1;
    })
    .map((n) => n.id);
}

export function startCanvasDrag(event: ReactPointerEvent, ctx: {
  viewport: CanvasViewport;
  marqueeRef: MutableRefObject<HTMLDivElement | null>;
  doc: BpDocument;
  defs: Record<string, BpNodeDef>;
  dispatch: (action: GraphAction) => void;
}) {
  const { viewport: { canvasRef, viewRef, toWorld, applyTransform, setView }, marqueeRef, doc, defs, dispatch } = ctx;
  const target = event.target as HTMLElement;
  const onEmpty = target === canvasRef.current ||
    target.classList.contains('bp-wires') || target.classList.contains('bp-nodes');
  if (!onEmpty) return;

  const element = canvasRef.current!;
  element.setPointerCapture(event.pointerId);

  const panning = event.button === 1 || event.shiftKey;
  const start = { x: event.clientX, y: event.clientY };
  const origin = { ...viewRef.current };
  const startWorld = toWorld(event.clientX, event.clientY);
  let moved = false;

  const onMove = (move: PointerEvent) => {
    const dx = move.clientX - start.x;
    const dy = move.clientY - start.y;
    if (!moved && Math.hypot(dx, dy) < CLICK_SLOP) return;
    moved = true;

    if (panning) {
      viewRef.current = { ...origin, x: origin.x + dx, y: origin.y + dy };
      applyTransform();
      return;
    }

    const now = toWorld(move.clientX, move.clientY);
    const box = marqueeRef.current;
    if (box) drawMarquee(box, element, start, move, startWorld, now);
  };

  trackPointer(element, onMove, (up) => {
    if (!up) {
      if (marqueeRef.current) marqueeRef.current.style.display = 'none';
      viewRef.current = { ...origin };
      applyTransform();
    }

    const box = marqueeRef.current;
    if (box) box.style.display = 'none';

    if (!moved) dispatch({ type: 'SELECT_NONE' });
    else if (panning) setView({ ...viewRef.current });
    else if (box) dispatch({ type: 'SELECT', ids: nodesInBox(box, doc, defs) });
  });
}

export function startNodeDrag(event: ReactPointerEvent, nodeId: string, ctx: {
  selection: BpSelection;
  nodeById: Map<string, BpNode>;
  viewport: CanvasViewport;
  nodeElements: MutableRefObject<Map<string, HTMLDivElement>>;
  draggedOffsets: MutableRefObject<DragOffsets | null>;
  redrawWires: (movedIds?: Set<string>) => void;
  dispatch: (action: GraphAction) => void;
}) {
  const { selection, nodeById, viewport: { viewRef }, nodeElements, draggedOffsets, redrawWires, dispatch } = ctx;
  const target = event.target as HTMLElement;
  if (target.closest('.bp-nodrag')) return;
  event.stopPropagation();

  const element = event.currentTarget as HTMLElement;
  element.setPointerCapture(event.pointerId);

  const ids = selection.nodes.includes(nodeId) ? selection.nodes : [nodeId];
  const start = { x: event.clientX, y: event.clientY };
  const origins = new Map(
    ids.map((id) => {
      const node = nodeById.get(id)!;
      return [id, { x: node.x, y: node.y }];
    }),
  );
  let moved = false;

  const place = (id: string, x: number, y: number) => {
    const el = nodeElements.current.get(id);
    if (el) el.style.transform = `translate(${x}px, ${y}px)`;
  };

  const onMove = (move: PointerEvent) => {
    const dx = (move.clientX - start.x) / viewRef.current.k;
    const dy = (move.clientY - start.y) / viewRef.current.k;
    if (!moved && Math.hypot(move.clientX - start.x, move.clientY - start.y) < CLICK_SLOP) return;
    moved = true;

    const offsets: DragOffsets = new Map();
    for (const id of ids) {
      offsets.set(id, { dx, dy });
      const origin = origins.get(id)!;
      place(id, origin.x + dx, origin.y + dy);
    }
    draggedOffsets.current = offsets;
    redrawWires(new Set(ids));
  };

  trackPointer(element, onMove, (up) => {
    const offsets = draggedOffsets.current;
    draggedOffsets.current = null;

    if (!moved) {
      dispatch({ type: 'SELECT', ids: [nodeId], additive: event.shiftKey || event.ctrlKey });
      return;
    }
    if (up && offsets) {
      const { dx, dy } = offsets.get(nodeId)!;
      dispatch({ type: 'MOVE_NODES', ids, dx, dy });
    } else {
      for (const id of ids) {
        const origin = origins.get(id)!;
        place(id, origin.x, origin.y);
      }
      redrawWires(new Set(ids));
    }
  });
}

function compatiblePins(doc: BpDocument, defs: Record<string, BpNodeDef>, nodeId: string, pin: BpPinDef) {
  const compatible = new Set<string>();
  for (const other of doc.nodes) {
    const def = defs[other.def];
    if (!def) continue;
    if (other.id === nodeId) continue;
    for (const candidate of def.pins) {
      if (canConnect(pin, candidate)) compatible.add(pinKey(other.id, candidate.id));
    }
  }
  return compatible;
}

const defsByNode = (doc: BpDocument, defs: Record<string, BpNodeDef>) => {
  const map: Record<string, BpNodeDef> = {};
  for (const node of doc.nodes) {
    const def = defs[node.def];
    if (def) map[node.id] = def;
  }
  return map;
};

export function startWireDrag(event: ReactPointerEvent, nodeId: string, pin: BpPinDef, ctx: {
  doc: BpDocument;
  defs: Record<string, BpNodeDef>;
  nodeById: Map<string, BpNode>;
  toWorld: (clientX: number, clientY: number) => { x: number; y: number };
  previewRef: MutableRefObject<SVGPathElement | null>;
  setConnect: (connect: ConnectState | null) => void;
  onRequestNode: (worldX: number, worldY: number, from?: { node: string; pin: string }) => void;
  dispatch: (action: GraphAction) => void;
}) {
  const { doc, defs, nodeById, toWorld, previewRef, setConnect, onRequestNode, dispatch } = ctx;
  event.stopPropagation();
  const element = event.currentTarget as HTMLElement;
  element.setPointerCapture(event.pointerId);

  const compatible = compatiblePins(doc, defs, nodeId, pin);
  setConnect({ node: nodeId, pin: pin.id, compatible });

  const node = nodeById.get(nodeId)!;
  const anchor = pinAnchor(node, defs[node.def], pin.id, pin.dir);

  const onMove = (move: PointerEvent) => {
    const world = toWorld(move.clientX, move.clientY);
    previewRef.current?.setAttribute('d', wirePath(anchor.x, anchor.y, world.x, world.y));
  };

  trackPointer(element, onMove, (up) => {
    previewRef.current?.setAttribute('d', '');
    setConnect(null);

    if (!up) return;

    const dropped = document.elementFromPoint(up.clientX, up.clientY) as HTMLElement | null;
    const pinElement = dropped?.closest('[data-pin]') as HTMLElement | null;

    if (!pinElement) {
      const world = toWorld(up.clientX, up.clientY);
      onRequestNode(world.x, world.y, { node: nodeId, pin: pin.id });
      return;
    }

    const targetNode = pinElement.dataset.node!;
    const targetPin = pinElement.dataset.pin!;
    if (targetNode === nodeId || !compatible.has(pinKey(targetNode, targetPin))) return;

    const wire = pin.dir === 'out'
      ? { from: { node: nodeId, pin: pin.id }, to: { node: targetNode, pin: targetPin } }
      : { from: { node: targetNode, pin: targetPin }, to: { node: nodeId, pin: pin.id } };
    dispatch({ type: 'ADD_WIRE', wire, defs: defsByNode(doc, defs) });
  });
}
