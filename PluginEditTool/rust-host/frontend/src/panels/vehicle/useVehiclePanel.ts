import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { getNif } from '../../core/backend';
import { errorText } from '../../core/errors';
import { holdUnsaved } from '../../core/unsavedWork';
import type { StrokeView, ViewportStroke } from '../nif/nifViewportStroke';
import { useVehicleFiles, type Run } from './useVehicleFiles';
import {
  cutGeometry, emptyProject, globalTriangle, slicePlane,
  type Box, type CutReply, type Part, type Project, type Vec3,
} from './vehicleModel';

export type Tool = 'piece' | 'paint' | 'box' | 'lasso' | 'seat' | 'lamp';
export type Combine = 'replace' | 'add' | 'remove' | 'toggle';
export interface Selection { middles: Vec3[]; triangles: number[]; }
export interface SliceForm { axis: 0 | 1 | 2; keepAbove: boolean; offset: number; limitToSelection: boolean; }

const NOTHING: Selection = { middles: [], triangles: [] };

export function useVehiclePanel() {
  const [project, setProject] = useState<Project>(emptyProject);
  const [saved, setSaved] = useState(() => JSON.stringify(emptyProject()));
  const [cut, setCut] = useState<CutReply | null>(null);
  const [selection, setSelection] = useState<Selection>(NOTHING);
  const [partIndex, setPartIndex] = useState(-1);
  const [tool, setTool] = useState<Tool>('piece');
  const [combine, setCombine] = useState<Combine>('add');
  const [through, setThrough] = useState(false);
  const [busy, setBusy] = useState(false);
  const [log, setLog] = useState<string[]>([]);
  const [revision, setRevision] = useState(0);
  const [cutFor, setCutFor] = useState('');
  const [cutFailedFor, setCutFailedFor] = useState('');
  const selectionRef = useRef(selection);
  const projectRef = useRef(project);
  const selectGenRef = useRef(0);
  const selectChainRef = useRef<Promise<void>>(Promise.resolve());
  useEffect(() => { selectionRef.current = selection; }, [selection]);
  useEffect(() => { projectRef.current = project; }, [project]);

  const note = useCallback((lines: string[]) => setLog(current => [...current, ...lines].slice(-50)), []);
  const run: Run = useCallback(async (label, action) => {
    const nif = getNif();
    if (!nif) return;
    setBusy(true);
    try {
      await action(nif);
    } catch (error) {
      note([`${label} failed: ${errorText(error)}`]);
    } finally { setBusy(false); }
  }, [note]);

  const dirty = JSON.stringify(project) !== saved;
  useEffect(() => dirty ? holdUnsaved('vehicle', 'vehicle project') : undefined, [dirty]);

  const planKey = JSON.stringify([project.source, project.parts, project.deleted, project.lamps, project.lamp_radius]);
  const wanted = `${revision}:${planKey}`;
  const previewStale = !!project.source && cutFor !== wanted;
  const cutting = !!project.source && !!getNif() && cutFor !== wanted && cutFailedFor !== wanted;
  useEffect(() => {
    const nif = getNif();
    const current = projectRef.current;
    if (!nif || !current.source) return;
    let live = true;
    const load = async () => {
      const reply = JSON.parse(await nif.VehicleCut(current.source, JSON.stringify({ project: current }))) as CutReply;
      const held = selectionRef.current.middles;
      const kept = held.length
        ? JSON.parse(await nif.VehicleSelect(current.source,
          JSON.stringify({ cut: { project: current }, selection: held }))) as Selection
        : NOTHING;
      if (!live) return;
      selectGenRef.current += 1;
      setCut(reply);
      selectionRef.current = kept;
      setSelection(kept);
      setCutFor(wanted);
      setCutFailedFor('');
      if (reply.warnings.length) note(reply.warnings.map(warning => `Warning: ${warning}`));
    };
    load()
      .catch(error => {
        if (!live) return;
        setCutFailedFor(wanted);
        note([`Preview failed: ${errorText(error)}`]);
      });
    return () => { live = false; };
  }, [wanted, note]);

  const reload = useCallback(() => setRevision(n => n + 1), []);
  const replaceProject = useCallback((next: Project) => {
    selectGenRef.current += 1;
    setProject(next);
    setSaved(JSON.stringify(next));
    setSelection(NOTHING);
    selectionRef.current = NOTHING;
    setPartIndex(-1);
    setCut(null);
    setCutFor('');
    setCutFailedFor('');
  }, []);
  const markSaved = useCallback((done: Project) => setSaved(JSON.stringify(done)), []);
  const files = useVehicleFiles({ project, setProject, replaceProject, markSaved, dirty, run, note, reload });

  const gesture = (value: Record<string, unknown>) => {
    const gen = selectGenRef.current;
    const task = selectChainRef.current.then(() => run('Select', async nif => {
      if (selectGenRef.current !== gen) return;
      const currentProject = projectRef.current;
      const request = { cut: { project: currentProject }, selection: selectionRef.current.middles, gesture: value };
      const next = JSON.parse(await nif.VehicleSelect(currentProject.source, JSON.stringify(request))) as Selection;
      if (selectGenRef.current !== gen) return;
      selectionRef.current = next;
      setSelection(next);
    }));
    selectChainRef.current = task.catch(() => undefined);
    return task;
  };

  const pointAt = (block: number, vertex: number): Vec3 | null => {
    const surface = cut?.surfaces[block];
    if (!surface) return null;
    const at = surface.triangles[vertex] * 3;
    return [surface.positions[at], surface.positions[at + 1], surface.positions[at + 2]];
  };

  const pick = (block: number, vertex: number) => {
    if (!cut || previewStale) return;
    const point = pointAt(block, vertex);
    if (tool === 'seat' && point) {
      setProject(current => current.driver_seat
        ? { ...current, passenger_seats: [...current.passenger_seats, point] }
        : { ...current, driver_seat: point });
    } else if (tool === 'lamp' && point) {
      setProject(current => ({ ...current, lamps: [...current.lamps, point] }));
    } else if (tool !== 'seat' && tool !== 'lamp') {
      void gesture({ kind: 'piece', triangle: globalTriangle(cut.surfaces, block, vertex), mode: combine });
    }
  };
  const pickRef = useRef(pick);
  useEffect(() => { pickRef.current = pick; });
  const onPickVertex = useCallback((block: number, vertex: number) => pickRef.current(block, vertex), []);

  const stroke: ViewportStroke | undefined = tool === 'paint' || tool === 'box' || tool === 'lasso' ? {
    mode: tool,
    onPaint: hits => {
      if (!cut || previewStale) return;
      const triangles = [...new Set(hits.map(([block, vertex]) => globalTriangle(cut.surfaces, block, vertex)))];
      void gesture({ kind: 'paint', triangles, mode: combine });
    },
    onArea: (view: StrokeView) => {
      if (!cut || previewStale) return;
      void gesture({ kind: 'polygon', ...view, through, mode: combine });
    },
  } : undefined;

  const geometry = useMemo(() => cut ? cutGeometry(cut, new Set(selection.triangles)) : null, [cut, selection.triangles]);

  const clearSelection = () => {
    selectGenRef.current += 1;
    selectionRef.current = NOTHING;
    setSelection(NOTHING);
  };
  const mirrorSelection = () => gesture({ kind: 'mirror' });

  const patchPart = (index: number, patch: Partial<Part>) =>
    setProject(current => {
      const target = current.parts[index];
      if (!target) return current;
      const oldName = patch.name !== undefined ? (target.name || cut?.project?.parts[index]?.name || '') : '';
      const nextName = patch.name !== undefined ? patch.name : target.name;
      return {
        ...current,
        parts: current.parts.map((part, i) => {
          if (i === index) return { ...part, ...patch };
          if (patch.name !== undefined && oldName && part.parent === oldName) {
            return { ...part, parent: nextName || undefined };
          }
          return part;
        }),
      };
    });

  const patchTargetPart = (target: Part, patch: Partial<Part>) =>
    setProject(current => {
      const idx = current.parts.indexOf(target);
      if (idx < 0) return current;
      return { ...current, parts: current.parts.map((part, i) => i === idx ? { ...part, ...patch } : part) };
    });

  const addPart = () => {
    const part: Part = { name: '', kind: 'general' };
    if (selection.middles.length) part.selection = { middles: selection.middles };
    setPartIndex(project.parts.length);
    setProject(current => ({ ...current, parts: [...current.parts, part] }));
  };
  const removePart = (index: number) => {
    setPartIndex(-1);
    setProject(current => {
      const removed = current.parts[index];
      const removedName = removed?.name || cut?.project?.parts[index]?.name || '';
      return {
        ...current,
        parts: current.parts
          .filter((_, i) => i !== index)
          .map(part => (removedName && part.parent === removedName ? { ...part, parent: undefined } : part)),
      };
    });
  };
  const movePart = (index: number, step: -1 | 1) => {
    const to = index + step;
    if (to < 0 || to >= project.parts.length) return;
    const parts = [...project.parts];
    [parts[index], parts[to]] = [parts[to], parts[index]];
    setPartIndex(to);
    setProject(current => ({ ...current, parts }));
  };

  const assignSelection = (index: number) =>
    patchPart(index, { selection: { middles: selection.middles }, region: undefined });
  const showPart = (index: number) => {
    const owned = cut?.owner.flatMap((owner, triangle) => owner === index ? [triangle] : []) ?? [];
    void gesture({ kind: 'paint', triangles: owned, mode: 'replace' });
  };

  const fit = async (nif: NonNullable<ReturnType<typeof getNif>>, kind: string) => {
    const request = { kind, cut: { project: projectRef.current }, selection: selectionRef.current.middles };
    return JSON.parse(await nif.VehicleFit(projectRef.current.source, JSON.stringify(request)));
  };

  const fuseWheel = (index: number) => run('Fit wheel', async nif => {
    const target = projectRef.current.parts[index];
    if (!target) return;
    const wheel = await fit(nif, 'wheel') as { centre: Vec3; radius: number; width: number };
    patchTargetPart(target, {
      region: { kind: 'wheel', centre: wheel.centre, radius: wheel.radius, width: wheel.width, fused: true },
      selection: undefined, pivot: undefined, radius: undefined, width: undefined,
    });
  });

  const boxPart = (index: number) => run('Box from selection', async nif => {
    const target = projectRef.current.parts[index];
    if (!target) return;
    const { boxes } = await fit(nif, 'delete_boxes') as { boxes: Box[] };
    const kind = target.kind === 'brake_lens' ? 'rear_glass' : 'box';
    patchTargetPart(target, { region: { kind, boxes }, selection: undefined });
  });

  const slicePart = (index: number, form: SliceForm) => run('Slice', async nif => {
    const target = projectRef.current.parts[index];
    if (!target) return;
    const planes = [slicePlane(form.axis, form.keepAbove, form.offset)];
    const limits = form.limitToSelection ? (await fit(nif, 'delete_boxes') as { boxes: Box[] }).boxes : undefined;
    patchTargetPart(target, { region: { kind: 'slice', planes, limits }, selection: undefined });
  });

  const deleteSelection = () => run('Delete', async nif => {
    const { boxes } = await fit(nif, 'delete_boxes') as { boxes: Box[] };
    setSelection(NOTHING);
    selectionRef.current = NOTHING;
    setProject(current => ({ ...current, deleted: [...current.deleted, ...boxes] }));
  });

  return {
    ...files, project, setProject, cut, geometry, selection, partIndex, setPartIndex, tool, setTool, combine, setCombine,
    through, setThrough, busy: busy || cutting, log, note, dirty, stroke, onPickVertex, clearSelection, mirrorSelection,
    patchPart, addPart, removePart, movePart, assignSelection, showPart, fuseWheel, boxPart, slicePart, deleteSelection,
  };
}

export type VehiclePanelModel = ReturnType<typeof useVehiclePanel>;
