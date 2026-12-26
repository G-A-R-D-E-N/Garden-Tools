import { useState } from 'react';
import type { CellHost } from '../../../core/backend';
import { errorText } from '../../../core/errors';
import { EMPTY_SELECTION, type NavSelection } from './navmeshBuffers';
import {
  auditCellNavmesh, checkNavmesh, problemSummary, runNavmeshAction, type GenerateSettings, type NavmeshProblem,
} from './navmeshApi';
import {
  coverTarget, deleteTriangles, deleteVertices, edgeSlot, flipEdge, makeTriangle, togglePreferred, type NavEdit, type NavModel,
} from './navmeshModel';
import type { NavTool } from './navmeshShared';
import type { NavmeshDraft } from './useNavmeshDraft';
import type { NavmeshLoad, NavmeshRunner } from './useNavmeshSession';

function problemTarget(model: NavModel | null, p: NavmeshProblem): { selection: NavSelection; tool: NavTool } | null {
  const t = p.triangle >= 0 ? model?.triangles[p.triangle] : undefined;
  if (t && p.edge >= 0 && p.edge < 3) {
    return { selection: { vertices: [], triangles: [], edge: [t.v[p.edge], t.v[(p.edge + 1) % 3]] }, tool: 'edge' };
  }
  return p.triangle >= 0 ? { selection: { vertices: [], triangles: [p.triangle], edge: null }, tool: 'triangle' } : null;
}

export function useNavmeshEditCommands({ draft, busy, fail, setMessage, setTool }: {
  draft: NavmeshDraft;
  busy: boolean;
  fail: (text: string) => void;
  setMessage: (text: string) => void;
  setTool: (tool: NavTool) => void;
}) {
  const { model, setModelState, past, setPast, future, setFuture, selection, setSelection, setModel } = draft;

  const apply = (edit: NavEdit, select?: NavSelection) => {
    if (edit.error !== undefined) { fail(edit.error); return; }
    setModel(edit.model);
    setSelection(select ?? EMPTY_SELECTION);
    setMessage('');
  };

  return {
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
    selectProblem: (p: NavmeshProblem) => {
      const target = problemTarget(model, p);
      if (!target) return;
      setSelection(target.selection);
      setTool(target.tool);
    },
  };
}

export function useNavmeshMeshCommands({ cellKey, draft, load, runner, settings, master, fail }: {
  cellKey: string | null | undefined;
  draft: NavmeshDraft;
  load: NavmeshLoad;
  runner: NavmeshRunner;
  settings: GenerateSettings;
  master: boolean;
  fail: (text: string) => void;
}) {
  const { dirty } = draft;
  const { current, setCurrent, loadMesh, reload } = load;
  const { run, save } = runner;
  const [confirmDelete, setConfirmDelete] = useState(false);

  const createNavmesh = async (after?: (key: string) => Promise<void>) => {
    let created = '';
    const ok = await run('create', async (c, p, s) => {
      created = String((await runNavmeshAction(c, 'CreateNavmesh', p, cellKey ?? '', '', {}, s)).created ?? '');
      return `created navmesh ${created}`;
    }, after ? () => after(created) : undefined);
    return ok ? created : '';
  };

  const generate = async () => {
    if (!cellKey) return;
    const target = current ?? await createNavmesh(reload);
    if (!target) return;
    await run('generate', async (c, p, s) => {
      const r = await runNavmeshAction(c, 'GenerateNavmesh', p, cellKey, target, settings, s);
      const note = Number(r.modelsWithoutCollision) > 0 ? `; ${r.modelsWithoutCollision} models have no collision` : '';
      return `generated ${r.vertices} vertices, ${r.triangles} triangles from ${r.soupTriangles} collision triangles (cell size ${Number(r.cellSize).toFixed(1)}${note})`;
    }, () => reload(target));
  };

  const removeNavmesh = async () => {
    if (!current || !cellKey) return;
    if (!master && !confirmDelete) { setConfirmDelete(true); return; }
    setConfirmDelete(false);
    const key = current;
    await run(master ? 'sink' : 'delete', async (c, p, s) => {
      await runNavmeshAction(c, master ? 'SinkNavmesh' : 'DeleteNavmesh', p, cellKey, key, {}, s);
      return master ? 'sunk and disabled; a master navmesh is never deleted' : 'deleted';
    }, () => reload(null));
  };

  return {
    confirmDelete,
    choose: (key: string) => {
      if (dirty) { fail('Save or discard the edits to this navmesh before choosing another one.'); return; }
      setCurrent(key); setConfirmDelete(false); void loadMesh(key);
    },
    save,
    discard: () => { void loadMesh(current); },
    create: () => { if (cellKey) void createNavmesh(reload); },
    generate: () => void generate(),
    removeNavmesh: () => void removeNavmesh(),
  };
}

export function useNavmeshAnalysisCommands({ cell, cellKey, draft, load, runner, say, fail, setProblems }: {
  cell: CellHost | null | undefined;
  cellKey: string | null | undefined;
  draft: NavmeshDraft;
  load: NavmeshLoad;
  runner: NavmeshRunner;
  say: (text: string) => void;
  fail: (text: string) => void;
  setProblems: (problems: NavmeshProblem[]) => void;
}) {
  const { model, selection, liveRef } = draft;
  const { current } = load;
  const { save, withSaved } = runner;
  const coverAt = model ? coverTarget(model, selection.edge) : null;
  const selectedCover = coverAt !== null && typeof coverAt !== 'string' ? coverAt.covered : null;

  return {
    dropToGround: () => {
      const indices = liveRef.current.selection.vertices;
      if (indices.length === 0) { fail('Select vertices to drop to the ground.'); return; }
      void withSaved('drop to ground', async (c, p, key, k, s) => {
        const r = await runNavmeshAction(c, 'DropNavmeshToGround', p, k, key, { indices, reach: 64 }, s);
        return `dropped ${r.moved} of ${indices.length} vertices onto the surface below`;
      });
    },
    selectedCover,
    toggleCoverSelectedEdge: () => {
      const target = model ? coverTarget(model, selection.edge) : 'Pick a navmesh first.';
      if (typeof target === 'string') { fail(target); return; }
      const cover = !target.covered;
      void withSaved(cover ? 'mark cover' : 'clear cover', async (c, p, key, k, s) => {
        const r = await runNavmeshAction(c, 'SetNavmeshCover', p, k, key, { edges: [{ triangle: target.tri, edge: target.slot, cover }] }, s);
        return cover ? `marked ${Number(r.added)} cover edge` : `cleared ${Number(r.removed)} cover edge`;
      });
    },
    findCover: () => void withSaved('find cover', async (c, p, key, k, s) => {
      const r = await runNavmeshAction(c, 'FindNavmeshCover', p, k, key, {}, s);
      return `found ${r.covers} cover edges`;
    }),
    finalize: () => void withSaved('finalize', async (c, p, key, k, s) => {
      const r = await runNavmeshAction(c, 'FinalizeNavmesh', p, k, key, {}, s);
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
    audit: () => {
      if (!cell || !cellKey) { fail('Load a cell first.'); return; }
      void (async () => {
        try {
          if (!(await save())) return;
          const res = await auditCellNavmesh(cell, cellKey);
          setProblems(res.problems);
          say(res.summary);
        } catch (e) { fail(errorText(e)); }
      })();
    },
  };
}
