import { useMemo, useState } from 'react';
import type { NifTree, TreeField } from './nifTree';

export function useNifFieldEdits(tree: NifTree, saving: boolean) {
  const [edits, setEdits] = useState<Record<string, unknown>>({});

  const orig = useMemo(() => {
    const m: Record<string, unknown> = {};
    for (const b of tree.blocks) for (const f of b.fields) m[`${b.id}::${f.key}`] = f.value;
    return m;
  }, [tree]);

  const dirtyKeys = Object.keys(edits);
  const dirtyCount = dirtyKeys.length;

  const cur = (id: number, f: TreeField) => {
    const k = `${id}::${f.key}`;
    return k in edits ? edits[k] : f.value;
  };
  const setVal = (id: number, key: string, value: unknown) => {
    if (saving) return;
    const k = `${id}::${key}`;
    setEdits(prev => {
      const next = { ...prev };
      if (JSON.stringify(value) === JSON.stringify(orig[k])) delete next[k];
      else next[k] = value;
      return next;
    });
  };
  const revertField = (id: number, key: string) => {
    if (saving) return;
    setEdits(prev => { const n = { ...prev }; delete n[`${id}::${key}`]; return n; });
  };
  const isDirty = (id: number, key: string) => `${id}::${key}` in edits;

  const buildEdits = () => dirtyKeys.map(k => {
    const [idStr, key] = k.split('::');
    const id = Number(idStr);
    const block = tree.blocks.find(b => b.id === id);
    return { id, cat: block?.cat ?? '', key, value: edits[k] };
  });
  const snapshotEdits = () => {
    const submitted = edits;
    return () => setEdits(prev => {
      const next = { ...prev };
      for (const k of Object.keys(submitted)) if (JSON.stringify(prev[k]) === JSON.stringify(submitted[k])) delete next[k];
      return next;
    });
  };
  const revertAll = () => setEdits({});

  return { dirtyCount, cur, setVal, revertField, isDirty, buildEdits, snapshotEdits, revertAll };
}
