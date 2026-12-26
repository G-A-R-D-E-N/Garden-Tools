import { useCallback, useEffect, useRef, useState } from 'react';
import type { CellHost } from '../../../core/backend';
import { errorText } from '../../../core/errors';
import { listNavmeshes, loadNavmesh, saveGeometry, type NavmeshEntry, type NavmeshProblem } from './navmeshApi';
import type { NavmeshDraft } from './useNavmeshDraft';

export type NavmeshSection = {
  cell?: CellHost | null;
  cellKey?: string | null;
  patchPlugin?: string;
  appendLog: (line: string) => void;
  ensurePatch: () => Promise<string | null>;
  exclusive: (run: () => Promise<boolean>, label?: string) => Promise<boolean>;
  mutate: (label: string, patch: string, from: string | null,
    act: (c: CellHost, sessionId?: number | null) => Promise<string | null>, reloadRefs?: boolean) => Promise<string | null>;
};

export type NavmeshLoad = ReturnType<typeof useNavmeshLoad>;
export type NavmeshRunner = ReturnType<typeof useNavmeshRun>;

export function useNavmeshLoad({ cell, cellKey, draft, fail, setProblems }: {
  cell: CellHost | null | undefined;
  cellKey: string | null | undefined;
  draft: NavmeshDraft;
  fail: (text: string) => void;
  setProblems: (problems: NavmeshProblem[]) => void;
}) {
  const { resetDraft, setModelState } = draft;
  const [navmeshes, setNavmeshes] = useState<NavmeshEntry[]>([]);
  const [current, setCurrent] = useState<string | null>(null);
  const loadSeqRef = useRef(0);
  const loadedCellRef = useRef<string | null>(null);

  const loadMesh = useCallback(async (key: string | null) => {
    const seq = ++loadSeqRef.current;
    resetDraft();
    setProblems([]);
    if (!cell || !key) return;
    try {
      const loaded = await loadNavmesh(cell, key);
      if (seq === loadSeqRef.current) setModelState(loaded);
    } catch (e) { if (seq === loadSeqRef.current) fail(errorText(e)); }
  }, [cell, fail, resetDraft, setModelState, setProblems]);

  const reload = useCallback(async (prefer: string | null) => {
    if (!cell || !cellKey) return;
    const seq = ++loadSeqRef.current;
    try {
      const rows = await listNavmeshes(cell, cellKey);
      if (seq !== loadSeqRef.current) return;
      loadedCellRef.current = cellKey;
      setNavmeshes(rows);
      const same = rows.find(r => r.formKey.toLowerCase() === prefer?.toLowerCase());
      const next = (same ?? rows[0])?.formKey ?? null;
      setCurrent(next);
      await loadMesh(next);
    } catch (e) { fail(errorText(e)); }
  }, [cell, cellKey, fail, loadMesh]);

  return { navmeshes, current, setCurrent, loadedCellRef, loadMesh, reload };
}

export function useNavmeshRun({ section, draft, load, setBusy, say, fail }: {
  section: NavmeshSection;
  draft: NavmeshDraft;
  load: NavmeshLoad;
  setBusy: (busy: boolean) => void;
  say: (text: string) => void;
  fail: (text: string) => void;
}) {
  const { cell, cellKey, ensurePatch, exclusive, mutate } = section;
  const { dirty, model } = draft;
  const { current, loadedCellRef, reload } = load;
  const [patch, setPatch] = useState('');

  const run = async (label: string, work: (c: CellHost, patch: string, sessionId?: number | null) => Promise<string>, after?: () => Promise<void>) => {
    if (!cell || !cellKey) return false;
    let ok = false;
    await exclusive(async () => {
      setBusy(true);
      try {
        const target = await ensurePatch();
        if (!target) { fail(`${label}: no patch plugin chosen.`); return false; }
        setPatch(target);
        let result = '';
        const failure = await mutate(`navmesh ${label}`, target, null, async (c, sessionId) => { result = await work(c, target, sessionId); return null; }, false);
        if (failure !== null) { fail(`${label}: ${failure}`); if (!dirty) await reload(current); return false; }
        if (result) say(result);
        if (after) await after();
        ok = true;
        return true;
      } catch (e) { fail(`${label}: ${errorText(e)}`); return false; } finally { setBusy(false); }
    }, `navmesh ${label}`);
    return ok;
  };

  const save = async (): Promise<boolean> => {
    const draftCell = loadedCellRef.current;
    if (!dirty || !current || !model || !draftCell) return true;
    return run('save', async (c, p, session) => {
      await saveGeometry(c, p, draftCell, current, model, session);
      return 'saved. Portal links, doors and covers were rebuilt from the geometry; run Finalize and Find Cover again.';
    }, draftCell === cellKey ? () => reload(current) : undefined);
  };

  const withSaved = async (label: string, job: (c: CellHost, p: string, key: string, k: string, session?: number | null) => Promise<string>) => {
    if (!current || !cellKey) { fail(`${label}: pick or create a navmesh first.`); return; }
    if (!(await save())) return;
    await run(label, (c, p, session) => job(c, p, current, cellKey, session), () => reload(current));
  };

  return { patch, run, save, withSaved };
}

export function useNavmeshCellSync({ active, shown, cellKey, draft, load, save }: {
  active: boolean;
  shown: boolean;
  cellKey: string | null | undefined;
  draft: NavmeshDraft;
  load: NavmeshLoad;
  save: () => Promise<boolean>;
}) {
  const { dirty, clearModel } = draft;
  const { loadedCellRef, reload } = load;
  useEffect(() => {
    if (!active && !shown) return;
    const draftCell = loadedCellRef.current;
    if (dirty && (draftCell === cellKey || !active)) return;
    if (!active && draftCell === cellKey) return;
    if (!dirty && draftCell !== cellKey) clearModel();
    void (async () => {
      if (dirty && !(await save())) return;
      await reload(null);
    })();
  }, [active, shown, cellKey]); // eslint-disable-line react-hooks/exhaustive-deps -- constraint: runs only when the mode or the cell changes
}
