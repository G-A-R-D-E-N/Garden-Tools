import { useCallback, useEffect, useRef, useState, type KeyboardEvent } from 'react';
import { pushHistory, redoHistory, undoHistory, type UndoHistory } from '../util/undoHistory';

export interface UndoEntry {
  label: string;
  scope?: { plugin: string; formKey: string };
  undo: () => void | boolean | Promise<void | boolean>;
  redo: () => void | boolean | Promise<void | boolean>;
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
  const drop = useCallback((match: (entry: UndoEntry) => boolean) => setHistory(h => ({
    undo: h.undo.filter(entry => !match(entry)), redo: h.redo.filter(entry => !match(entry)),
  })), []);

  const undo = useCallback(() => {
    const entry = history.undo.at(-1);
    if (!entry || busyRef.current) return;
    const result = entry.undo();
    if (!(result instanceof Promise)) {
      if (result === false) drop(item => item === entry); else setHistory(h => undoHistory(h, entry));
      return;
    }
    busyRef.current = true;
    setBusy(true);
    void result.then(kept => {
      if (kept === false) drop(item => item === entry);
      else setHistory(h => h.undo.at(-1) === entry ? undoHistory(h, entry) : { ...h, undo: h.undo.filter(item => item !== entry) });
    })
      .catch(() => {}).finally(() => { busyRef.current = false; setBusy(false); });
  }, [history, drop]);

  const redo = useCallback(() => {
    const entry = history.redo.at(-1);
    if (!entry || busyRef.current) return;
    const result = entry.redo();
    if (!(result instanceof Promise)) {
      if (result === false) drop(item => item === entry); else setHistory(h => redoHistory(h, entry));
      return;
    }
    busyRef.current = true;
    setBusy(true);
    void result.then(kept => {
      if (kept === false) drop(item => item === entry);
      else setHistory(h => h.redo.at(-1) === entry ? redoHistory(h, entry) : h);
    })
      .catch(() => {}).finally(() => { busyRef.current = false; setBusy(false); });
  }, [history, drop]);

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
    drop,
    undoEntry: history.undo.at(-1),
    redoEntry: history.redo.at(-1),
    undo,
    redo,
    canUndo: !busy && history.undo.length > 0,
    canRedo: !busy && history.redo.length > 0,
    scopeRef,
    onKeyDown,
  };
}
