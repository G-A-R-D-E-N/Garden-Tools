import { useEffect, useRef, useState, type MouseEvent as ReactMouseEvent, type WheelEvent as ReactWheelEvent } from 'react';
import type { HkxAuthoringModel } from './behaviorAuthoringClient';
import type { BgsLayoutNode } from './bgsGraphLayout';

export function useBgsViewport(model: HkxAuthoringModel | null, viewMode: 'graph' | 'tree') {
  const [zoom, setZoom] = useState(0.85);
  const [pan, setPan] = useState({ x: 24, y: 24 });
  const [panning, setPanning] = useState(false);
  const [viewportSize, setViewportSize] = useState({ width: 1100, height: 680 });

  const canvasRef = useRef<HTMLDivElement | null>(null);
  const panOrigin = useRef<{ x: number; y: number; px: number; py: number } | null>(null);

  useEffect(() => {
    const el = canvasRef.current;
    if (!el) return;
    const sync = () => {
      if (el.clientWidth > 0 && el.clientHeight > 0) {
        setViewportSize({ width: el.clientWidth, height: el.clientHeight });
      }
    };
    sync();
    if (typeof ResizeObserver !== 'undefined') {
      const ro = new ResizeObserver(sync);
      ro.observe(el);
      return () => ro.disconnect();
    }
    window.addEventListener('resize', sync);
    return () => window.removeEventListener('resize', sync);
  }, [model, viewMode]);

  const startPan = (e: ReactMouseEvent<HTMLDivElement>) => {
    if (e.button !== 0) return;
    setPanning(true);
    panOrigin.current = { x: e.clientX, y: e.clientY, px: pan.x, py: pan.y };
  };

  const movePan = (e: ReactMouseEvent<HTMLDivElement>) => {
    if (!panning || !panOrigin.current) return;
    setPan({
      x: panOrigin.current.px + (e.clientX - panOrigin.current.x),
      y: panOrigin.current.py + (e.clientY - panOrigin.current.y),
    });
  };

  const endPan = () => {
    setPanning(false);
    panOrigin.current = null;
  };

  const wheel = (e: ReactWheelEvent<HTMLDivElement>) => {
    e.preventDefault();
    const factor = e.deltaY < 0 ? 1.12 : 0.89;
    setZoom(z => Math.min(2, Math.max(0.2, Number((z * factor).toFixed(3)))));
  };

  const zoomOut = () => setZoom(z => Math.max(0.2, Number((z - 0.15).toFixed(2))));
  const zoomIn = () => setZoom(z => Math.min(2, Number((z + 0.15).toFixed(2))));

  const fit = () => {
    setZoom(0.8);
    setPan({ x: 24, y: 24 });
  };

  const center = (n: BgsLayoutNode) => {
    setPan({
      x: Math.round(viewportSize.width / 2 - (n.x + n.width / 2) * zoom),
      y: Math.round(viewportSize.height / 2 - (n.y + n.height / 2) * zoom),
    });
  };

  return { canvasRef, zoom, pan, panning, viewportSize, startPan, movePan, endPan, wheel, zoomOut, zoomIn, fit, center };
}
