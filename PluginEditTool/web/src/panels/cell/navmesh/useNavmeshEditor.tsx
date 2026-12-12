import { useCallback, useEffect, useRef, useState, type ReactNode } from 'react';
import type { CellHost } from '../../../core/backend';
import { errorText } from '../../../core/errors';
import { EMPTY_SELECTION, type NavSelection } from './navmeshBuffers';
import {
  DEFAULT_GENERATE, checkNavmesh, isMasterNavmesh, listNavmeshes, loadNavmesh, problemSummary, runNavmeshAction,
  saveGeometry, type GenerateSettings, type NavmeshEntry, type NavmeshProblem,
} from './navmeshApi';
import {
  addVertex, coverTarget, deleteTriangles, deleteVertices, edgeSlot, flipEdge, makeTriangle, togglePreferred,
  type NavEdit, type NavModel, type NavVertex,
} from './navmeshModel';
import { attachNavmeshOverlay, type NavTool, type ViewportSceneApi } from './navmeshOverlay';
import NavmeshPanel from './NavmeshPanel';

type Section = {
  cell?: CellHost | null;
  cellKey?: string | null;
  patchPlugin?: string;
  appendLog: (line: string) => void;
  ensurePatch: () => Promise<string | null>;
  exclusive: (run: () => Promise<boolean>, label?: string) => Promise<boolean>;
  mutate: (label: string, patch: string, from: string | null,
    act: (c: CellHost) => Promise<string | null>, reloadRefs?: boolean) => Promise<string | null>;
};

export type NavmeshController = ReturnType<typeof useNavmeshEditor>['controller'];

const isTyping = (t: EventTarget | null) =>
  t instanceof HTMLElement && (t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.tagName === 'SELECT' || t.isContentEditable);

export default function useNavmeshEditor({ cell, cellKey, patchPlugin, appendLog, ensurePatch, exclusive, mutate }: Section) {
  const [active, setActive] = useState(false);
  const [shown, setShown] = useState(false);
  const [tool, setTool] = useState<NavTool>('vertex');
  const [navmeshes, setNavmeshes] = useState<NavmeshEntry[]>([]);
  const [current, setCurrent] = useState<string | null>(null);
  const [model, setModelState] = useState<NavModel | null>(null);
  const [past, setPast] = useState<NavModel[]>([]);
  const [future, setFuture] = useState<NavModel[]>([]);
  const [selection, setSelection] = useState<NavSelection>(EMPTY_SELECTION);
  const [busy, setBusy] = useState(false);
  const [message, setMessage] = useState('');
  const [problems, setProblems] = useState<NavmeshProblem[]>([]);
  const [settings, setSettings] = useState<GenerateSettings>(DEFAULT_GENERATE);
  const [confirmDelete, setConfirmDelete] = useState(false);
  const [patch, setPatch] = useState('');
  const dragBase = useRef<NavModel | null>(null);
  const overlay = useRef<ReturnType<typeof attachNavmeshOverlay> | null>(null);
  const loadSeq = useRef(0);
  const loadedCell = useRef<string | null>(null);
  const live = useRef({ active, shown, editing: active, tool, model, selection });
  // eslint-disable-next-line react-hooks/refs -- constraint: overlay handlers must read the live mirror; no edits while a run is in flight
  live.current = { active: active && !busy, shown: active || shown, editing: active, tool, model, selection };
  const dirty = past.length > 0;
  const patchName = patchPlugin || patch;
  const master = current !== null && (patchName === '' || isMasterNavmesh(current, patchName));

  const say = useCallback((text: string) => { setMessage(text); appendLog('• navmesh: ' + text); }, [appendLog]);
  const fail = useCallback((text: string) => { setMessage(text); appendLog('✗ navmesh: ' + text); }, [appendLog]);

  const setModel = (next: NavModel, record = true) => {
    if (record && live.current.model) { setPast(p => [...p, live.current.model as NavModel]); setFuture([]); }
    live.current = { ...live.current, model: next };
    setModelState(next);
  };

  const loadMesh = useCallback(async (key: string | null) => {
    const seq = ++loadSeq.current;
    setPast([]); setFuture([]); setSelection(EMPTY_SELECTION); setProblems([]); setModelState(null);
    live.current = { ...live.current, model: null };
    if (!cell || !key) return;
    try {
      const loaded = await loadNavmesh(cell, key);
      if (seq === loadSeq.current) setModelState(loaded);
    } catch (e) { if (seq === loadSeq.current) fail(errorText(e)); }
  }, [cell, fail]);

  const reload = useCallback(async (prefer: string | null) => {
    if (!cell || !cellKey) return;
    const seq = ++loadSeq.current;
    try {
      const rows = await listNavmeshes(cell, cellKey);
      if (seq !== loadSeq.current) return;
      loadedCell.current = cellKey;
      setNavmeshes(rows);
      const next = prefer && rows.some(r => r.formKey === prefer) ? prefer : (rows[0]?.formKey ?? null);
      setCurrent(next);
      await loadMesh(next);
    } catch (e) { fail(errorText(e)); }
  }, [cell, cellKey, fail, loadMesh]);

  useEffect(() => { overlay.current?.refresh(); }, [active, shown, tool, model, selection]);

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key.toLowerCase() !== 'e' || !e.ctrlKey || e.altKey || e.shiftKey || e.repeat || isTyping(e.target)) return;
      e.preventDefault();
      setActive(a => !a);
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);

  const apply = (edit: NavEdit, select?: NavSelection) => {
    if (edit.error !== undefined) { fail(edit.error); return; }
    setModel(edit.model);
    setSelection(select ?? EMPTY_SELECTION);
    setMessage('');
  };

  const run = async (label: string, work: (c: CellHost, patch: string) => Promise<string>, after?: () => Promise<void>) => {
    if (!cell || !cellKey) return false;
    let ok = false;
    await exclusive(async () => {
      setBusy(true);
      try {
        const target = await ensurePatch();
        if (!target) { fail(`${label}: no patch plugin chosen.`); return false; }
        setPatch(target);
        let result = '';
        const failure = await mutate(`navmesh ${label}`, target, null, async c => { result = await work(c, target); return null; }, false);
        if (failure !== null) { fail(`${label}: ${failure}`); return false; }
        if (result) say(result);
        if (after) await after();
        ok = true;
        return true;
      } catch (e) { fail(`${label}: ${errorText(e)}`); return false; } finally { setBusy(false); }
    }, `navmesh ${label}`);
    return ok;
  };

  const save = async (): Promise<boolean> => {
    const draftCell = loadedCell.current;
    if (!dirty || !current || !model || !draftCell) return true;
    return run('save', async (c, p) => {
      await saveGeometry(c, p, draftCell, current, model);
      return 'saved. Portal links, doors and covers were rebuilt from the geometry; run Finalize and Find Cover again.';
    }, draftCell === cellKey ? () => reload(current) : undefined);
  };

  useEffect(() => {
    if (!active && !shown) return;
    const draftCell = loadedCell.current;
    if (dirty && (draftCell === cellKey || !active)) return;
    if (!active && draftCell === cellKey) return;
    if (!dirty && draftCell !== cellKey) {
      setModelState(null);
      live.current = { ...live.current, model: null };
    }
    void (async () => {
      if (dirty && !(await save())) return;
      await reload(null);
    })();
  }, [active, shown, cellKey]); // eslint-disable-line react-hooks/exhaustive-deps

  const withSaved = async (label: string, job: (c: CellHost, p: string, key: string, k: string) => Promise<string>) => {
    if (!current || !cellKey) { fail(`${label}: pick or create a navmesh first.`); return; }
    if (!(await save())) return;
    await run(label, (c, p) => job(c, p, current, cellKey), () => reload(current));
  };

  const createNavmesh = async (after?: (key: string) => Promise<void>) => {
    let created = '';
    const ok = await run('create', async (c, p) => {
      created = String((await runNavmeshAction(c, 'CreateNavmesh', p, cellKey ?? '', '')).created ?? '');
      return `created navmesh ${created}`;
    }, after ? () => after(created) : undefined);
    return ok ? created : '';
  };

  const generate = async () => {
    if (!cellKey) return;
    const target = current ?? await createNavmesh(reload);
    if (!target) return;
    await run('generate', async (c, p) => {
      const r = await runNavmeshAction(c, 'GenerateNavmesh', p, cellKey, target, settings);
      const note = Number(r.modelsWithoutCollision) > 0 ? `; ${r.modelsWithoutCollision} models have no collision` : '';
      return `generated ${r.vertices} vertices, ${r.triangles} triangles from ${r.soupTriangles} collision triangles (cell size ${Number(r.cellSize).toFixed(1)}${note})`;
    }, () => reload(target));
  };

  const removeNavmesh = async () => {
    if (!current || !cellKey) return;
    if (!master && !confirmDelete) { setConfirmDelete(true); return; }
    setConfirmDelete(false);
    const key = current;
    await run(master ? 'sink' : 'delete', async (c, p) => {
      await runNavmeshAction(c, master ? 'SinkNavmesh' : 'DeleteNavmesh', p, cellKey, key);
      return master ? 'sunk and disabled; a master navmesh is never deleted' : 'deleted';
    }, () => reload(null));
  };

  const coverAt = model ? coverTarget(model, selection.edge) : null;
  const selectedCover = coverAt !== null && typeof coverAt !== 'string' ? coverAt.covered : null;

  const controller = {
    active, tool, navmeshes, current, master, model, selection, dirty, busy, message, problems, settings, confirmDelete,
    canUndo: past.length > 0, canRedo: future.length > 0,
    setActive, setTool, setSettings,
    choose: (key: string) => {
      if (dirty) { fail('Save or discard the edits to this navmesh before choosing another one.'); return; }
      setCurrent(key); setConfirmDelete(false); void loadMesh(key);
    },
    undo: () => {
      const prev = past[past.length - 1];
      if (!prev || !model || busy) return;
      setPast(past.slice(0, -1)); setFuture(f => [...f, model]); setModelState(prev); setSelection(EMPTY_SELECTION);
    },
    redo: () => {
      const next = future[future.length - 1];
      if (!next || !model || busy) return;
      setFuture(future.slice(0, -1)); setPast(p => [...p, model]); setModelState(next); setSelection(EMPTY_SELECTION);
    },
    makeTriangleFromSelection: () => {
      if (!model || selection.vertices.length !== 3) { fail('Select exactly three vertices first.'); return; }
      const [a, b, c] = selection.vertices;
      apply(makeTriangle(model, a, b, c), { vertices: [], triangles: [model.triangles.length], edge: null });
    },
    deleteSelection: () => {
      if (!model) return;
      if (selection.triangles.length) apply({ model: deleteTriangles(model, selection.triangles) });
      else if (selection.vertices.length) apply({ model: deleteVertices(model, selection.vertices) });
      else fail('Select triangles or vertices to delete.');
    },
    flipSelectedEdge: () => {
      if (!model || !selection.edge) { fail('Select an edge first.'); return; }
      const at = edgeSlot(model, selection.edge);
      if (!at) { fail('The selected edge no longer exists.'); return; }
      apply(flipEdge(model, at.tri, at.slot));
    },
    togglePreferredSelection: () => {
      if (!model || selection.triangles.length === 0) { fail('Select triangles to mark as preferred pathing.'); return; }
      setModel(togglePreferred(model, selection.triangles));
    },
    save,
    discard: () => { void loadMesh(current); },
    create: () => { if (cellKey) void createNavmesh(reload); },
    generate: () => void generate(),
    dropToGround: () => {
      const indices = live.current.selection.vertices;
      if (indices.length === 0) { fail('Select vertices to drop to the ground.'); return; }
      void withSaved('drop to ground', async (c, p, key, k) => {
        const r = await runNavmeshAction(c, 'DropNavmeshToGround', p, k, key, { indices, reach: 64 });
        return `dropped ${r.moved} of ${indices.length} vertices onto the surface below`;
      });
    },
    selectedCover,
    toggleCoverSelectedEdge: () => {
      const target = model ? coverTarget(model, selection.edge) : 'Pick a navmesh first.';
      if (typeof target === 'string') { fail(target); return; }
      const cover = !target.covered;
      void withSaved(cover ? 'mark cover' : 'clear cover', async (c, p, key, k) => {
        const r = await runNavmeshAction(c, 'SetNavmeshCover', p, k, key, { edges: [{ triangle: target.tri, edge: target.slot, cover }] });
        return cover ? `marked ${Number(r.added)} cover edge` : `cleared ${Number(r.removed)} cover edge`;
      });
    },
    findCover: () => void withSaved('find cover', async (c, p, key, k) => {
      const r = await runNavmeshAction(c, 'FindNavmeshCover', p, k, key);
      return `found ${r.covers} cover edges`;
    }),
    finalize: () => void withSaved('finalize', async (c, p, key, k) => {
      const r = await runNavmeshAction(c, 'FinalizeNavmesh', p, k, key);
      const failed = Number(r.naviFailed) > 0 ? `; ${r.naviFailed} NAVI entries could not be written` : '';
      return `finalized: ${r.doorsLinked} door triangles, ${r.borderLinks} border links, ${(r.neighbours as string[]).length} neighbour navmeshes overridden, ${r.naviEntries} NAVI entries written${failed}`;
    }),
    check: () => {
      if (!cell || !current) { fail('Pick a navmesh first.'); return; }
      void (async () => {
        try {
          if (!(await save())) return;
          const rows = await checkNavmesh(cell, current);
          setProblems(rows);
          say('check: ' + problemSummary(rows));
        } catch (e) { fail(errorText(e)); }
      })();
    },
    removeNavmesh: () => void removeNavmesh(),
    selectProblem: (p: NavmeshProblem) => {
      const t = p.triangle >= 0 ? model?.triangles[p.triangle] : undefined;
      if (t && p.edge >= 0 && p.edge < 3) {
        setSelection({ vertices: [], triangles: [], edge: [t.v[p.edge], t.v[(p.edge + 1) % 3]] });
        setTool('edge');
      } else if (p.triangle >= 0) { setSelection({ vertices: [], triangles: [p.triangle], edge: null }); setTool('triangle'); }
    },
  };
  const controllerRef = useRef(controller);
  // eslint-disable-next-line react-hooks/refs -- constraint: handlers must see the latest controller
  controllerRef.current = controller;

  const onSceneReady = useCallback((api: ViewportSceneApi) => {
    const handle = attachNavmeshOverlay(api, {
      state: () => live.current,
      onSelect: s => { setSelection(s); live.current = { ...live.current, selection: s }; },
      onMove: (m, done) => {
        if (!done) {
          if (!dragBase.current) dragBase.current = live.current.model;
          live.current = { ...live.current, model: m };
          setModelState(m);
          return;
        }
        const base = dragBase.current;
        dragBase.current = null;
        if (base) { setPast(p => [...p, base]); setFuture([]); }
      },
      onAddVertex: (p: NavVertex) => {
        const m = live.current.model;
        if (!m) return;
        const r = addVertex(m, p);
        if (r.error !== undefined) { fail(r.error); return; }
        setModel(r.model);
        setSelection({ vertices: [r.index as number], triangles: [], edge: null });
      },
      onKey: e => {
        const c = controllerRef.current;
        if (!live.current.active || isTyping(e.target)) return false;
        const k = e.key.toLowerCase();
        if (k === 'delete') { c.deleteSelection(); return true; }
        if (k === 'escape') { setSelection(EMPTY_SELECTION); return true; }
        if (e.ctrlKey && k === 'd') return true;
        if (e.ctrlKey && k === 'z' && !e.shiftKey) { if (c.canUndo) c.undo(); return true; }
        if (e.ctrlKey && (k === 'y' || (k === 'z' && e.shiftKey))) { if (c.canRedo) c.redo(); return true; }
        return false;
      },
    });
    overlay.current = handle;
    return () => { handle.dispose(); overlay.current = null; };
  }, [fail]);

  const panel: ReactNode = active ? <NavmeshPanel c={controller} /> : null;
  return { active, setShown, onSceneReady, panel, controller };
}

export function useSceneAttach<H>(first: (host: H) => () => void, second: (host: H) => () => void) {
  return useCallback((host: H) => {
    const detachFirst = first(host);
    const detachSecond = second(host);
    return () => { detachSecond(); detachFirst(); };
  }, [first, second]);
}
