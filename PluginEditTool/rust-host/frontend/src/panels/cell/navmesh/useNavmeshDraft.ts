import { useCallback, useRef, useState } from 'react';
import { EMPTY_SELECTION, type NavSelection } from './navmeshBuffers';
import type { NavModel } from './navmeshModel';
import type { NavTool } from './navmeshShared';

export type NavmeshDraft = ReturnType<typeof useNavmeshDraft>;

export function useNavmeshDraft({ active, shown, busy, tool }: { active: boolean; shown: boolean; busy: boolean; tool: NavTool }) {
  const [model, setModelState] = useState<NavModel | null>(null);
  const [past, setPast] = useState<NavModel[]>([]);
  const [future, setFuture] = useState<NavModel[]>([]);
  const [selection, setSelection] = useState<NavSelection>(EMPTY_SELECTION);
  const dragBaseRef = useRef<NavModel | null>(null);
  const liveRef = useRef({ active, shown, editing: active, tool, model, selection });
  // eslint-disable-next-line react-hooks/refs -- constraint: overlay handlers must read the live mirror; no edits while a run is in flight
  liveRef.current = { active: active && !busy, shown: active || shown, editing: active, tool, model, selection };
  const dirty = past.length > 0;

  const setModel = useCallback((next: NavModel, record = true) => {
    const before = liveRef.current.model;
    if (record && before) { setPast(p => [...p, before]); setFuture([]); }
    liveRef.current = { ...liveRef.current, model: next };
    setModelState(next);
  }, []);

  const clearModel = useCallback(() => {
    setModelState(null);
    liveRef.current = { ...liveRef.current, model: null };
  }, []);

  const resetDraft = useCallback(() => {
    setPast([]); setFuture([]); setSelection(EMPTY_SELECTION);
    clearModel();
  }, [clearModel]);

  return {
    model, setModelState, past, setPast, future, setFuture, selection, setSelection, dirty,
    dragBaseRef, liveRef, setModel, clearModel, resetDraft,
  };
}
