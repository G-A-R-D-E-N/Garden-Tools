import { useEffect, useRef, useState } from 'react';
import { errorText } from '../../../core/errors';
import type { NifHost } from '../../../core/hosts/nif';
import { holdUnsaved } from '../../../core/unsavedWork';
import { useDialogs } from '../../../core/useDialogs';
import { parseTable, type SegmentTable } from '../../../nifmodes/segmentsModel';
import type { NifGeo, NifShapeGeo } from '../nifGeo';
import { baseName } from '../nifPanelText';
import type { SkinToolReport } from '../skinToolsClient';
import {
  DEFAULT_SETTINGS, extendStroke, extent, isMaskTool, shiftTool, strokeRequest, verticesWithin,
  type PaintDisplay, type PaintPoint, type PaintSettings, type PaintTool,
} from './paintModel';
import { usePaintStrokes } from './usePaintStrokes';

const RADIUS_PER_EXTENT = 1 / 30;

async function readGeo(raw: Promise<string>): Promise<NifGeo> {
  const parsed = JSON.parse(await raw) as NifGeo & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  if (!parsed.shapes?.length) throw new Error('no shapes');
  return parsed;
}

const withSegment = (settings: PaintSettings, table: SegmentTable | null): PaintSettings => {
  const segment = table && settings.segment < table.segments.length ? settings.segment : 0;
  const subs = table?.segments[segment]?.subSegments.length ?? 0;
  const sub = settings.subSegment !== null && settings.subSegment < subs ? settings.subSegment : 0;
  return { ...settings, segment, subSegment: subs ? sub : null };
};

const described = (op: string, report: SkinToolReport): string => {
  if (op === 'segment_paint') {
    return report.saved === '' ? 'No triangle changed segment.'
      : `Moved ${report.changed} of ${report.inReach} triangle(s) in reach.`;
  }
  const reach = `${report.inReach} in reach, ${report.skipped} skipped`;
  return report.saved === '' ? `No vertex changed (${reach}).`
    : `Painted ${report.changed} vertex(es) (${reach}).`;
};

export function usePaintSession({ nif, nifPath, appendLog, onDirtyChange, isTemporaryCopy }: {
  nif: NifHost;
  nifPath: string;
  appendLog: (line: string) => void;
  onDirtyChange: (dirty: boolean) => void;
  isTemporaryCopy: (path: string) => boolean;
}) {
  const [loaded, setLoaded] = useState<{ path: string; from: string; geo: NifGeo } | null>(null);
  const [block, setBlock] = useState(-1);
  const [settings, setSettings] = useState<PaintSettings>(DEFAULT_SETTINGS);
  const [display, setDisplay] = useState<PaintDisplay>('weights');
  const [wireframe, setWireframe] = useState(false);
  const [reference, setReference] = useState<NifGeo | null>(null);
  const [table, setTable] = useState<SegmentTable | null>(null);
  const [masks, setMasks] = useState<Record<number, ReadonlySet<number>>>({});
  const [trail, setTrail] = useState<PaintPoint[]>([]);
  const [busy, setBusy] = useState(false);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [sending, setSending] = useState(false);
  const busyRef = useRef(false);
  const strokeRef = useRef<{ tool: PaintTool; points: PaintPoint[] } | null>(null);
  const gradientRef = useRef<PaintPoint | null>(null);

  const shape: NifShapeGeo | undefined = loaded?.geo.shapes.find(s => s.block === block);
  const masked = masks[block];
  const strokes = usePaintStrokes(nif, loaded?.path ?? '');
  const { confirm } = useDialogs();
  const dirty = strokes.count > 0 || sending;
  const temporary = loaded !== null && isTemporaryCopy(loaded.path);

  useEffect(() => { onDirtyChange(dirty); }, [dirty, onDirtyChange]);
  useEffect(() => () => onDirtyChange(false), [onDirtyChange]);
  useEffect(() => (dirty ? holdUnsaved('nif', 'paint strokes') : undefined), [dirty]);

  const exclusive = async (work: () => Promise<void>) => {
    if (busyRef.current) return;
    busyRef.current = true;
    setBusy(true);
    setError('');
    try {
      await work();
    } catch (e) {
      setError(errorText(e));
      appendLog(`✗ weight paint -- ${errorText(e)}`);
    } finally {
      busyRef.current = false;
      setBusy(false);
    }
  };

  const readTable = async (path: string, shapeBlock: number) => {
    setTable(null);
    if (shapeBlock < 0) return;
    const raw = JSON.parse(await nif.Segments(path, shapeBlock)) as Partial<SegmentTable> & { error?: string };
    if (raw.error) throw new Error(raw.error);
    const next = parseTable(raw, shapeBlock);
    setTable(next);
    setSettings(current => withSegment(current, next));
  };

  const read = async (from: string) => {
    if (!nif.GeoSkinned) throw new Error('this host build cannot read skin weights');
    return readGeo(nif.GeoSkinned(from));
  };

  const show = async (path: string, from: string, geo: NifGeo, keep: boolean) => {
    if (from === path) strokes.baseline(path, geo.source ?? '');
    const shapes = geo.shapes.filter(s => s.block !== undefined);
    const next = keep && shapes.some(s => s.block === block) ? block : (shapes.find(s => s.skinned) ?? shapes[0])?.block ?? -1;
    setLoaded({ path, from, geo });
    setBlock(next);
    if (!keep) {
      setMasks({});
      gradientRef.current = null;
      setTrail([]);
      setSettings(current => ({
        ...current, radius: extent(geo.shapes) * RADIUS_PER_EXTENT, bone: 0, locked: [], segment: 0, subSegment: null,
      }));
    }
    await readTable(from, next);
  };

  const load = () => exclusive(async () => {
    const path = nifPath.trim();
    if (!path) throw new Error('pick a NIF first');
    if (strokes.pending() && !await confirm({
      title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard',
      message: `Loading ${baseName(path)} discards the unsaved paint strokes.`,
    })) return;
    setNotice('');
    const geo = await read(path);
    await strokes.discard();
    await show(path, path, geo, false);
  });

  const refresh = async (path: string, from: string) => show(path, from, await read(from), true);

  const resetInput = () => {
    gradientRef.current = null;
    setTrail([]);
    setNotice('');
  };

  const undo = () => exclusive(async () => {
    if (!loaded) return;
    resetInput();
    await refresh(loaded.path, await strokes.undo());
  });

  const discard = () => exclusive(async () => {
    if (!loaded) return;
    resetInput();
    await strokes.discard();
    await refresh(loaded.path, loaded.path);
  });

  const save = () => exclusive(async () => {
    if (!loaded) return;
    if (temporary) {
      appendLog('✗ this is a temporary copy of a dropped NIF -- use Browse… to open the original file to save');
      return;
    }
    resetInput();
    const count = strokes.count;
    await strokes.save();
    const text = `Saved ${count} stroke(s) to ${baseName(loaded.path)}.`;
    setNotice(text);
    appendLog(`✓ ${text}`);
    await refresh(loaded.path, loaded.path);
  });

  const pickShape = (next: number) => exclusive(async () => {
    setBlock(next);
    gradientRef.current = null;
    setTrail([]);
    setSettings(current => ({ ...current, bone: 0, locked: [] }));
    if (loaded) await readTable(loaded.from, next);
  });

  const loadReference = () => exclusive(async () => {
    const path = await nif.BrowseForFile('Select a reference body', 'NIF mesh (*.nif)|*.nif|All files|*.*');
    if (!path) return;
    setReference(await readGeo(nif.Geo(path)));
    appendLog(`• reference body ${baseName(path)}`);
  });

  const send = (tool: PaintTool, centers: PaintPoint[], end: PaintPoint | null) => exclusive(async () => {
    try {
      if (!loaded) return;
      setNotice('');
      setSending(true);
      const { op, args } = strokeRequest(settings, tool, block, centers, end, [...(masks[block] ?? [])]);
      const { report, shown } = await strokes.add({ op, args: JSON.stringify(args) });
      const text = described(op, report);
      setNotice(text);
      appendLog(`• ${text}`);
      if (shown) await refresh(loaded.path, shown);
    } finally {
      setSending(false);
      setTrail([]);
    }
  });

  const applyMask = (tool: PaintTool, point: PaintPoint) => {
    if (!shape) return;
    const hit = verticesWithin(shape.verts, point, settings.radius);
    setMasks(current => {
      const next = new Set(current[block]);
      for (const vertex of hit) {
        if (tool === 'mask') next.add(vertex);
        else next.delete(vertex);
      }
      return { ...current, [block]: next };
    });
  };

  const refusal = (tool: PaintTool): string => {
    if (isMaskTool(tool)) return '';
    if (tool === 'segment') return table?.segments.length ? '' : 'this shape has no dismemberment segments';
    return shape?.skin?.bones.length ? '' : 'this shape has no skin weights';
  };

  const start = (point: PaintPoint, shift: boolean): boolean => {
    if (busyRef.current || !shape) return false;
    const tool = shiftTool(settings.tool, shift);
    const refused = refusal(tool);
    setError(refused);
    if (refused) return false;
    if (tool === 'flood') {
      void send(tool, [point], null);
      return false;
    }
    if (tool === 'gradient') {
      const from = gradientRef.current;
      gradientRef.current = from ? null : point;
      if (from) void send(tool, [from], point);
      else setTrail([point]);
      return false;
    }
    strokeRef.current = { tool, points: [point] };
    if (isMaskTool(tool)) applyMask(tool, point);
    else setTrail([point]);
    return true;
  };

  const move = (point: PaintPoint) => {
    const stroke = strokeRef.current;
    if (!stroke) return;
    if (isMaskTool(stroke.tool)) applyMask(stroke.tool, point);
    else if (extendStroke(stroke.points, point, settings.radius)) setTrail([...stroke.points]);
  };

  const end = () => {
    const stroke = strokeRef.current;
    strokeRef.current = null;
    if (stroke && !isMaskTool(stroke.tool)) void send(stroke.tool, stroke.points, null);
  };

  const change = (patch: Partial<PaintSettings>) => {
    if (patch.tool !== undefined) {
      gradientRef.current = null;
      setTrail([]);
      if (patch.tool === 'segment') setDisplay('segments');
      else setDisplay('weights');
    }
    setSettings(current => (patch.segment === undefined ? { ...current, ...patch } : withSegment({ ...current, ...patch }, table)));
  };

  const clearMask = () => setMasks(current => ({ ...current, [block]: new Set() }));

  return {
    loaded, shape, block, settings, change, display, setDisplay, wireframe, setWireframe, reference, setReference, table, masked,
    clearMask, trail, busy, notice, error, load, loadReference, pickShape, start, move, end,
    pending: strokes.count, temporary, undo, discard, save,
  };
}

export type PaintSession = ReturnType<typeof usePaintSession>;
