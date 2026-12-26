import { useCallback, useEffect, useRef, useState, type MutableRefObject } from 'react';
import type { BpNode, BpViewport } from './graphModel';
import { NODE_WIDTH } from './graphModel';
import type { GraphAction } from './graphReducer';

const MIN_SCALE = 0.15;
const MAX_SCALE = 2.5;
const INITIAL_VIEW: BpViewport = { x: 60, y: 60, k: 1 };

export function useCanvasViewport() {
  const canvasRef = useRef<HTMLDivElement | null>(null);
  const nodeLayerRef = useRef<HTMLDivElement | null>(null);
  const wireGroupRef = useRef<SVGGElement | null>(null);

  const viewRef = useRef<BpViewport>({ ...INITIAL_VIEW });
  const [view, setView] = useState<BpViewport>({ ...INITIAL_VIEW });

  const applyTransform = useCallback(() => {
    const { x, y, k } = viewRef.current;
    const transform = `translate(${x}px, ${y}px) scale(${k})`;
    if (nodeLayerRef.current) nodeLayerRef.current.style.transform = transform;
    if (wireGroupRef.current) {
      wireGroupRef.current.setAttribute('transform', `translate(${x} ${y}) scale(${k})`);
    }
    if (canvasRef.current) {
      const size = 24 * k;
      canvasRef.current.style.backgroundSize = `${size}px ${size}px`;
      canvasRef.current.style.backgroundPosition = `${x}px ${y}px`;
    }
  }, []);

  useEffect(applyTransform, [applyTransform]);

  const toWorld = useCallback((clientX: number, clientY: number) => {
    const rect = canvasRef.current?.getBoundingClientRect();
    const { x, y, k } = viewRef.current;
    return {
      x: ((clientX - (rect?.left ?? 0)) - x) / k,
      y: ((clientY - (rect?.top ?? 0)) - y) / k,
    };
  }, []);

  useEffect(() => {
    const element = canvasRef.current;
    if (!element) return undefined;

    let frame = 0;
    const onWheel = (event: WheelEvent) => {
      event.preventDefault();
      const rect = element.getBoundingClientRect();
      const px = event.clientX - rect.left;
      const py = event.clientY - rect.top;
      const current = viewRef.current;

      const worldX = (px - current.x) / current.k;
      const worldY = (py - current.y) / current.k;
      const k = Math.min(MAX_SCALE, Math.max(MIN_SCALE, current.k * (event.deltaY < 0 ? 1.1 : 1 / 1.1)));

      viewRef.current = { k, x: px - worldX * k, y: py - worldY * k };
      applyTransform();

      if (!frame) {
        frame = requestAnimationFrame(() => {
          frame = 0;
          setView({ ...viewRef.current });
        });
      }
    };

    element.addEventListener('wheel', onWheel, { passive: false });
    return () => {
      element.removeEventListener('wheel', onWheel);
      if (frame) cancelAnimationFrame(frame);
    };
  }, [applyTransform]);

  const [stage, setStage] = useState({ width: 0, height: 0 });

  useEffect(() => {
    const element = canvasRef.current;
    if (!element) return;

    const observer = new ResizeObserver((entries) => {
      const box = entries[0]?.contentRect;
      if (box) setStage({ width: box.width, height: box.height });
    });
    observer.observe(element);
    return () => observer.disconnect();
  }, []);

  const centreOn = useCallback((worldX: number, worldY: number, minScale = 0) => {
    const rect = canvasRef.current?.getBoundingClientRect();
    if (!rect) return;

    const k = Math.max(viewRef.current.k, minScale);
    viewRef.current = { k, x: rect.width / 2 - worldX * k, y: rect.height / 2 - worldY * k };
    applyTransform();
    setView({ ...viewRef.current });
  }, [applyTransform]);

  return {
    canvasRef, nodeLayerRef, wireGroupRef, viewRef, view, setView,
    applyTransform, toWorld, stage, centreOn,
  };
}

export type CanvasViewport = ReturnType<typeof useCanvasViewport>;

export interface CanvasApi {
  focusNode: (nodeId: string) => void;
  centerWorld: () => { x: number; y: number };
  toWorld: (clientX: number, clientY: number) => { x: number; y: number };
}

export function useCanvasApi(
  apiRef: MutableRefObject<CanvasApi | null> | undefined,
  { canvasRef, viewRef, toWorld, centreOn }: CanvasViewport,
  nodeById: Map<string, BpNode>,
  dispatch: (action: GraphAction) => void,
) {
  useEffect(() => {
    if (!apiRef) return;
    apiRef.current = {
      focusNode: (nodeId: string) => {
        const node = nodeById.get(nodeId);
        const rect = canvasRef.current?.getBoundingClientRect();
        if (!node || !rect) return;

        centreOn(node.x + NODE_WIDTH / 2, node.y + 40, 0.6);
        dispatch({ type: 'SELECT', ids: [nodeId] });
      },
      centerWorld: () => {
        const rect = canvasRef.current?.getBoundingClientRect();
        const { x, y, k } = viewRef.current;
        return {
          x: ((rect?.width ?? 800) / 2 - x) / k,
          y: ((rect?.height ?? 600) / 2 - y) / k,
        };
      },
      toWorld,
    };
  }, [apiRef, canvasRef, viewRef, nodeById, centreOn, dispatch, toWorld]);
}
