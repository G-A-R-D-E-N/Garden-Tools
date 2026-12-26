import { pushHistory, redoHistory, undoHistory } from '../../util/undoHistory';
import { initialUvs, sameUvs, type UvMap, type UvShape } from './nifUvModel';
import type { UvDerived, UvState } from './useUvState';

export type UvEdits = ReturnType<typeof uvEdits>;

function channelOps(s: UvState, { dirty }: UvDerived, appendLog: (line: string) => void) {
  const { shapes, channel, setChannel, setDoc, setSel, modal, setView, saving, shape, pickShape } = s;
  const refuseWhileGesture = (what: string): boolean => {
    if (!modal) return false;
    appendLog(`✗ finish or cancel the transform before ${what}`);
    return true;
  };
  const pickChannel = (next: number) => {
    if (saving || next === channel) return;
    if (refuseWhileGesture('switching channels')) return;
    if (dirty) { appendLog('✗ save or revert the current channel first'); return; }
    setChannel(next);
    setView(null);
    const withData = shapes.filter(s => (next === 1 ? (s.uvs2?.length ?? 0) : s.uvs.length) > 0);
    if (withData.length > 0 && shape && !withData.some(s => s.block === shape.block)) pickShape(withData[0].block);
    setSel(new Set<number>());
    setDoc({ cur: initialUvs(shapes, next), hist: { undo: [], redo: [] } });
  };
  return { refuseWhileGesture, pickChannel };
}

function historyOps({ base, setDoc, setModal, saving }: UvState) {
  const undo = () => {
    if (saving) return;
    setModal(null);
    setDoc(d => { const prev = d.hist.undo.at(-1); return prev ? { cur: prev, hist: undoHistory(d.hist, d.cur) } : d; });
  };
  const redo = () => { if (saving) return; setModal(null); setDoc(d => { const next = d.hist.redo.at(-1); return next ? { cur: next, hist: redoHistory(d.hist, d.cur) } : d; }); };
  const revert = () => { if (saving) return; setModal(null); setDoc(d => ({ cur: base, hist: pushHistory(d.hist, d.cur) })); };
  return { undo, redo, revert };
}

function applyOps(s: UvState, appendLog: (line: string) => void) {
  const { setDoc, sel, setModal, setWorking, saving, blk, uvs } = s;
  const applyUvs = (fn: (u: number[]) => number[], allowEmpty = false) => {
    if (saving || blk === undefined || (!allowEmpty && !sel.size)) return;
    setModal(null);
    setDoc(d => {
      const prev = d.cur[blk];
      const next = fn(prev);
      if (next.length === prev.length && next.every((x, i) => x === prev[i])) return d;
      return { cur: { ...d.cur, [blk]: next }, hist: pushHistory(d.hist, d.cur) };
    });
  };
  const run = async (what: string, task: () => Promise<void>) => {
    setWorking(true);
    try {
      await task();
    } catch (e) {
      appendLog(`✗ ${what} failed -- ${e instanceof Error ? e.message : String(e)}`);
    } finally {
      setWorking(false);
    }
  };
  const applyRemote = (what: string, op: (u: number[]) => Promise<number[] | null>, allowEmpty = false) => {
    if (saving || blk === undefined || (!allowEmpty && !sel.size)) return;
    const block = blk, from = uvs;
    setModal(null);
    void run(what, async () => {
      const next = await op(from);
      if (next) setDoc(d => (d.cur[block] !== from || sameUvs(from, next) ? d : { cur: { ...d.cur, [block]: next }, hist: pushHistory(d.hist, d.cur) }));
    });
  };
  return { applyUvs, run, applyRemote };
}

function batchOps(s: UvState, run: (what: string, task: () => Promise<void>) => Promise<void>) {
  const { shapes, doc, setDoc, setModal, saving } = s;
  const applyAllRemote = (what: string, compute: (from: UvMap) => Promise<Map<number, number[]> | null>) => {
    if (saving) return;
    const from = doc.cur;
    setModal(null);
    void run(what, async () => {
      const out = await compute(from);
      if (!out) return;
      setDoc(d => {
        if (d.cur !== from) return d;
        const cur = { ...d.cur };
        let changed = false;
        for (const [block, next] of out) {
          if (sameUvs(from[block] ?? [], next)) continue;
          cur[block] = next;
          changed = true;
        }
        return changed ? { cur, hist: pushHistory(d.hist, d.cur) } : d;
      });
    });
  };
  const eachShape = (op: (s: UvShape, u: number[]) => Promise<number[]>) => async (from: UvMap) => {
    const out = new Map<number, number[]>();
    for (const s of shapes) {
      const u = from[s.block] ?? [];
      if (u.length) out.set(s.block, await op(s, u));
    }
    return out;
  };
  return { applyAllRemote, eachShape };
}

export function uvEdits(s: UvState, d: UvDerived, appendLog: (line: string) => void) {
  const apply = applyOps(s, appendLog);
  return { ...channelOps(s, d, appendLog), ...apply, ...batchOps(s, apply.run), ...historyOps(s) };
}
