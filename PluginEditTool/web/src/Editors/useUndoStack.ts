import { useCallback, useEffect, useRef, useState, type KeyboardEvent } from 'react';
import { pushHistory, redoHistory, undoHistory, type UndoHistory } from '../util/undoHistory';

export interface UndoEntry {
  label: string;
  undo: () => void | Promise<void>;
  redo: () => void | Promise<void>;
}

const isTypingTarget = (target: EventTarget) =>
  target instanceof HTMLInputElement || target instanceof HTMLTextAreaElement || target instanceof HTMLSelectElement ||
  (target instanceof HTMLElement && target.closest('[contenteditable]:not([contenteditable="false"])') !== null);

export function useUndoStack() {
  const [history, setHistory] = useState<UndoHistory<UndoEntry>>({ undo: [], redo: [] });
  const [busy, setBusy] = useState(false);
  const busyRef = useRef(false);
  const scopeRef = useRef<HTMLElement>(null);
  useEffect(() => { scopeRef.current?.focus(); }, []);

  const push = useCallback((entry: UndoEntry) => setHistory(h => pushHistory(h, entry)), []);
  const reset = useCallback(() => setHistory({ undo: [], redo: [] }), []);

  const undo = useCallback(() => {
    const entry = history.undo.at(-1);
    if (!entry || busyRef.current) return;
    const result = entry.undo();
    if (!result) { setHistory(h => undoHistory(h, entry)); return; }
    busyRef.current = true;
    setBusy(true);
    void result.then(() => setHistory(h => h.undo.at(-1) === entry ? undoHistory(h, entry)
      : { ...h, undo: h.undo.filter(item => item !== entry) }))
      .catch(() => {}).finally(() => { busyRef.current = false; setBusy(false); });
  }, [history]);

  const redo = useCallback(() => {
    const entry = history.redo.at(-1);
    if (!entry || busyRef.current) return;
    const result = entry.redo();
    if (!result) { setHistory(h => redoHistory(h, entry)); return; }
    busyRef.current = true;
    setBusy(true);
    void result.then(() => setHistory(h => h.redo.at(-1) === entry ? redoHistory(h, entry) : h))
      .catch(() => {}).finally(() => { busyRef.current = false; setBusy(false); });
  }, [history]);

  const onKeyDown = (e: KeyboardEvent<HTMLElement>) => {
    if (!(e.ctrlKey || e.metaKey) || e.altKey || isTypingTarget(e.target)) return;
    const key = e.key.toLowerCase();
    if (key === 'z' && !e.shiftKey) {
      e.preventDefault();
      undo();
    } else if (key === 'y' || key === 'z') {
      e.preventDefault();
      redo();
    }
  };

  return {
    push,
    reset,
    undo,
    redo,
    canUndo: !busy && history.undo.length > 0,
    canRedo: !busy && history.redo.length > 0,
    scopeRef,
    onKeyDown,
  };
}
