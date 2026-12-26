import { useRef, useState } from 'react';
import type { NifHost } from '../../../core/hosts/nif';
import { parseSkinToolReport } from '../skinToolsClient';
import { useMeshScratch } from '../useMeshScratch';

export interface PaintStroke { op: string; args: string }

export function usePaintStrokes(nif: NifHost, path: string) {
  const left = useMeshScratch(nif, path);
  const right = useMeshScratch(nif, path);
  const flipped = useRef(false);
  const fileRef = useRef({ path: '', source: '' });
  const listRef = useRef<PaintStroke[]>([]);
  const [count, setCount] = useState(0);

  const preview = () => (flipped.current ? right : left);
  const spare = () => (flipped.current ? left : right);
  const update = (next: PaintStroke[]) => {
    listRef.current = next;
    setCount(next.length);
  };

  const held = async <T>(work: () => Promise<T>): Promise<T> => {
    left.hold();
    right.hold();
    try {
      return await work();
    } finally {
      left.settle();
      right.settle();
    }
  };

  const apply = async (stroke: PaintStroke, input: string, out: string) => {
    if (left.unmounted.current) throw new Error('painting was closed');
    const file = fileRef.current;
    return parseSkinToolReport(await nif.SkinToolOp(input, out, stroke.op, stroke.args, true, file.source, file.path));
  };

  const replay = async (strokes: PaintStroke[], final: string, work: string) => {
    let input = fileRef.current.path;
    for (const [i, stroke] of strokes.entries()) {
      const out = i === strokes.length - 1 ? final : work;
      if ((await apply(stroke, input, out)).saved === '') throw new Error('a pending stroke no longer applies; discard it');
      input = out;
    }
  };

  const discard = async () => {
    update([]);
    await Promise.all([left.clearStaging().catch(() => {}), right.clearStaging().catch(() => {})]);
  };

  const add = (stroke: PaintStroke) => held(async () => {
    const out = await preview().stagingPath();
    const report = await apply(stroke, listRef.current.length ? out : fileRef.current.path, out);
    if (report.saved) update([...listRef.current, stroke]);
    return { report, shown: report.saved ? out : '' };
  });

  const undo = () => held(async () => {
    const rest = listRef.current.slice(0, -1);
    if (!rest.length) {
      await discard();
      return fileRef.current.path;
    }
    const next = await spare().stagingPath();
    await replay(rest, next, next);
    flipped.current = !flipped.current;
    update(rest);
    return next;
  });

  const save = () => held(async () => {
    const strokes = listRef.current;
    const work = strokes.length > 1 ? await spare().stagingPath() : '';
    await replay(strokes, fileRef.current.path, work);
    await discard();
  });

  const baseline = (file: string, source: string) => { fileRef.current = { path: file, source }; };
  const pending = () => listRef.current.length > 0;

  return { count, pending, add, undo, save, discard, baseline };
}
