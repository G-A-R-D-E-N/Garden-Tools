import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import type { NifGeo } from './nifGeo';
import { transformSel, type PivotMode, type UvView } from '../../util/uvMath';
import { selectedTris, visibleVerts, type Align, type SelectMode } from '../../util/uvOps';
import type { Rect } from './nifUvPaint';
import { DEFAULT_XF, gestureXf, initialUvs, isUvShape, type Doc, type Gesture, type Xf } from './nifUvModel';

export type UvState = ReturnType<typeof useUvState>;
export type UvDerived = ReturnType<typeof deriveUv>;

export function useUvState(geo: NifGeo, onSavingChange: ((saving: boolean) => void) | undefined) {
  const shapes = useMemo(() => geo.shapes.filter(isUvShape), [geo]);
  const [channel, setChannel] = useState(0);
  const base = useMemo(() => initialUvs(shapes, channel), [shapes, channel]);
  const [doc, setDoc] = useState<Doc>(() => ({ cur: base, hist: { undo: [], redo: [] } }));
  const [chosen, setChosen] = useState<number | null>(null);
  const [sel, setSel] = useState<ReadonlySet<number>>(() => new Set<number>());
  const [modal, setModal] = useState<Gesture | null>(null);
  const [box, setBox] = useState<Rect | null>(null);
  const [view, setView] = useState<UvView | null>(null);
  const [texes, setTexes] = useState<Record<number, HTMLImageElement>>({});
  const [xf, setXf] = useState<Xf>(DEFAULT_XF);
  const [lock, setLock] = useState(true);
  const [pivotMode, setPivotMode] = useState<PivotMode>('centre');
  const [selectMode, setSelectMode] = useState<SelectMode>('vertex');
  const [allShapes, setAllShapes] = useState(false);
  const [hidden, setHidden] = useState<ReadonlySet<number>>(() => new Set<number>());
  const [weld, setWeld] = useState(0.001);
  const [alignTo, setAlignTo] = useState<Align>('centre');
  const [snapStep, setSnapStep] = useState(0.125);
  const [texelCentre, setTexelCentre] = useState(false);
  const [stretch, setStretch] = useState(false);
  const [seams, setSeams] = useState<ReadonlySet<number>>(() => new Set<number>());
  const [pins, setPins] = useState<ReadonlySet<number>>(() => new Set<number>());
  const [clipCount, setClipCount] = useState(0);
  const [saveBusy, setSaving] = useState(false);
  const [working, setWorking] = useState(false);
  const [saveError, setSaveError] = useState('');
  const saving = saveBusy || working;
  useEffect(() => {
    onSavingChange?.(saveBusy);
    return () => onSavingChange?.(false);
  }, [saveBusy, onSavingChange]);
  const clipRef = useRef<number[]>([]);
  const shape = shapes.find(s => s.block === chosen) ?? shapes[0];
  const blk = shape?.block;
  const uvs = blk === undefined ? [] : doc.cur[blk];
  const pickShape = useCallback((block: number) => {
    setChosen(block); setSel(new Set<number>()); setModal(null); setBox(null); setView(null); setHidden(new Set<number>());
    setSeams(new Set<number>()); setPins(new Set<number>());
  }, []);

  return {
    shapes, channel, setChannel, base, doc, setDoc, sel, setSel, modal, setModal, box, setBox, view, setView, texes, setTexes,
    xf, setXf, lock, setLock, pivotMode, setPivotMode, selectMode, setSelectMode, allShapes, setAllShapes, hidden, setHidden,
    weld, setWeld, alignTo, setAlignTo, snapStep, setSnapStep, texelCentre, setTexelCentre, stretch, setStretch,
    seams, setSeams, pins, setPins, clipCount, setClipCount, saveBusy, setSaving, setWorking, saveError, setSaveError,
    saving, clipRef, shape, blk, uvs, pickShape,
  };
}

export function deriveUv(s: UvState) {
  const { shapes, doc, base, modal, texes, blk, uvs, shape, hidden, sel, clipCount } = s;
  const dirtyBlocks = shapes.filter(s => doc.cur[s.block] !== base[s.block]).map(s => s.block);
  const dirty = dirtyBlocks.length > 0;
  const pending = dirty || modal !== null;
  const hasUv2 = shapes.some(s => (s.uvs2?.length ?? 0) > 0);
  const tex = blk === undefined ? undefined : texes[blk];
  const preview = modal ? transformSel(modal.start, modal.sel, gestureXf(modal, modal.pointer)) : null;
  const drawUvs = preview ?? uvs;
  const tris = shape?.tris ?? [];
  const vc = uvs.length >> 1;
  const vis = visibleVerts(vc, tris, hidden);
  const hideable = selectedTris(tris, vc, sel, hidden).length > 0;
  const canPaste = clipCount > 0 && clipCount === uvs.length;
  return { dirtyBlocks, dirty, pending, hasUv2, tex, drawUvs, tris, vc, vis, hideable, canPaste };
}
