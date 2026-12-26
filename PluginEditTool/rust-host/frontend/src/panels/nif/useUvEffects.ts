import { useEffect, useMemo, useRef, useState } from 'react';
import type { NifHost } from '../../core/backend';
import { frameView, type UvPoint, type UvView } from '../../util/uvMath';
import { selectedTris } from '../../util/uvOps';
import { uvIslands, uvStretch } from '../../util/uvHost';
import { paint } from './nifUvPaint';
import { EMPTY_UVS, modalLabel, type UvEditorProps, type UvShape } from './nifUvModel';
import type { UvDerived, UvState } from './useUvState';

export function useUvQueries(nif: NifHost, s: UvState, tris: number[], appendLog: (line: string) => void) {
  const { shape, sel, stretch, uvs, modal } = s;
  const [islandIds, setIslandIds] = useState<{ shape: UvShape; ids: number[] } | null>(null);
  const ids = islandIds && islandIds.shape === shape ? islandIds.ids : EMPTY_UVS;
  const shapeRef = useRef(shape);
  useEffect(() => { shapeRef.current = shape; }, [shape]);
  const islandCount = new Set(ids).size;
  const [stretchState, setStretchState] = useState<{ uvs: number[]; values: number[] } | null>(null);
  const stretchVals = stretch && !modal && stretchState?.uvs === uvs ? stretchState.values : null;
  const selIslandCount = useMemo(() => new Set(Array.from(sel).map(i => ids[i])).size, [sel, ids]);

  useEffect(() => {
    if (!shape) return;
    let live = true;
    uvIslands(nif, Math.floor(shape.verts.length / 3), shape.tris).then(r => { if (live) setIslandIds({ shape, ids: r }); })
      .catch(e => { if (live) appendLog(`✗ island query failed -- ${e instanceof Error ? e.message : String(e)}`); });
    return () => { live = false; };
  }, [shape, nif]);

  useEffect(() => {
    if (!stretch || !shape || modal) return;
    let live = true;
    uvStretch(nif, uvs, shape.verts, tris).then(values => { if (live) setStretchState({ uvs, values }); })
      .catch(e => { if (live) appendLog(`✗ stretch query failed -- ${e instanceof Error ? e.message : String(e)}`); });
    return () => { live = false; };
  }, [stretch, shape, tris, uvs, modal, nif]);

  return { ids, islandCount, shapeRef, stretchVals, selIslandCount };
}

export type UvQueries = ReturnType<typeof useUvQueries>;

export function useUvReporting(s: UvState, pending: boolean, { onDirtyChange, onSelectionChange, onApi }: UvEditorProps) {
  const { shapes, sel, setSel, blk, pickShape } = s;
  const reported = useRef<{ blk?: number; sel: ReadonlySet<number> } | null>(null);
  useEffect(() => {
    onDirtyChange(pending);
    return () => onDirtyChange(false);
  }, [pending, onDirtyChange]);

  useEffect(() => {
    if (!onSelectionChange) return;
    if (blk === undefined) {
      if (reported.current !== null) { reported.current = null; onSelectionChange(undefined, []); }
      return;
    }
    const prev = reported.current;
    if (prev && prev.blk === blk && prev.sel.size === sel.size && Array.from(sel).every(i => prev.sel.has(i))) return;
    reported.current = { blk, sel };
    onSelectionChange(blk, Array.from(sel));
  }, [sel, blk, onSelectionChange]);

  useEffect(() => {
    if (!onSelectionChange) return;
    return () => onSelectionChange(undefined, []);
  }, [onSelectionChange]);

  useEffect(() => {
    if (!onApi) return;
    onApi({
      applyPick: (block, verts) => {
        if (!shapes.some(s => s.block === block)) return false;
        if (block !== blk) pickShape(block);
        setSel(new Set(verts));
        return true;
      },
    });
    return () => onApi(null);
  }, [onApi, shapes, blk, pickShape]);
}

export function useUvCanvas({ nif, nifPath, texRoot }: UvEditorProps, s: UvState, d: UvDerived, q: UvQueries) {
  const { shape, view, setView, base, uvs, setTexes, sel, box, modal, hidden, seams, pins } = s;
  const { tex, drawUvs, vc, vis } = d;
  const { stretchVals } = q;
  const canvasRef = useRef<HTMLCanvasElement>(null);
  const hoverRef = useRef<UvPoint | null>(null);
  const requested = useRef(new Set<string>());

  const canvasSize = () => ({ w: canvasRef.current?.clientWidth || 600, h: canvasRef.current?.clientHeight || 400 });
  const viewOf = (): UvView => {
    if (view) return view;
    const { w, h } = canvasSize();
    return frameView(shape ? (base[shape.block] ?? []) : [], w, h);
  };
  const frameAll = () => { const { w, h } = canvasSize(); setView(frameView(uvs, w, h)); };

  useEffect(() => {
    if (!shape) return;
    const block = shape.block;
    const rel = shape.textures?.find(t => t.slot === 0)?.path;
    const key = `${texRoot}|${block}`;
    if (!rel || requested.current.has(key)) return;
    requested.current.add(key);
    nif.GetTexture(nifPath, rel, texRoot).then(url => {
      if (!url) return;
      const img = new Image();
      img.onload = () => setTexes(t => ({ ...t, [block]: img }));
      img.src = url;
    }).catch(() => {});
  }, [shape, nif, nifPath, texRoot]);

  useEffect(() => {
    const c = canvasRef.current;
    const ctx = c?.getContext('2d');
    if (!c || !ctx || !shape) return;
    const dpr = window.devicePixelRatio || 1;
    const w = c.clientWidth, h = c.clientHeight;
    if (c.width !== Math.round(w * dpr) || c.height !== Math.round(h * dpr)) {
      c.width = Math.round(w * dpr);
      c.height = Math.round(h * dpr);
    }
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    paint(ctx, {
      w, h, view: viewOf(), tris: shape.tris, uvs: drawUvs, sel, box, tex, label: modal ? modalLabel(modal) : '',
      faces: selectedTris(shape.tris, vc, sel, hidden), vis, hidden, stretch: stretchVals, seams, pins,
    });
  });

  return { canvasRef, hoverRef, viewOf, frameAll };
}

export type UvCanvas = ReturnType<typeof useUvCanvas>;
