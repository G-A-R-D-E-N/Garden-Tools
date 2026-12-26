import { useCallback, useEffect, useRef, useState, type Dispatch, type KeyboardEvent, type SetStateAction } from 'react';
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

type HistoryUpdate = (history: UndoHistory<UndoEntry>) => UndoHistory<UndoEntry>;
type StepOutcome = void | boolean | Promise<void | boolean>;
type DropEntry = (match: (entry: UndoEntry) => boolean) => void;

interface HistoryStep {
  entry: UndoEntry | undefined;
  busyRef: { current: boolean };
  setBusy: Dispatch<SetStateAction<boolean>>;
  setHistory: Dispatch<SetStateAction<UndoHistory<UndoEntry>>>;
  drop: DropEntry;
  run: (entry: UndoEntry) => StepOutcome;
  apply: (entry: UndoEntry) => HistoryUpdate;
  settle: (entry: UndoEntry) => HistoryUpdate;
}

function runHistoryStep(step: HistoryStep) {
  const { entry, busyRef, setBusy, setHistory, drop, run, apply, settle } = step;
  if (!entry || busyRef.current) return;
  const result = run(entry);
  if (!(result instanceof Promise)) {
    if (result === false) drop(item => item === entry);
    else setHistory(apply(entry));
    return;
  }
  busyRef.current = true;
  setBusy(true);
  void result.then(kept => {
    if (kept === false) drop(item => item === entry);
    else setHistory(settle(entry));
  })
    .catch(() => {}).finally(() => { busyRef.current = false; setBusy(false); });
}

const undoApply = (entry: UndoEntry): HistoryUpdate => history => undoHistory(history, entry);
const redoApply = (entry: UndoEntry): HistoryUpdate => history => redoHistory(history, entry);

const undoSettle = (entry: UndoEntry): HistoryUpdate => history =>
  history.undo.at(-1) === entry
    ? undoHistory(history, entry)
    : { ...history, undo: history.undo.filter(item => item !== entry) };

const redoSettle = (entry: UndoEntry): HistoryUpdate => history =>
  history.redo.at(-1) === entry ? redoHistory(history, entry) : history;

function handleUndoShortcut(e: KeyboardEvent<HTMLElement>, undo: () => void, redo: () => void) {
  if (!(e.ctrlKey || e.metaKey) || e.altKey || isTypingTarget(e.target)) return;
  const key = e.key.toLowerCase();
  if (key === 'z' && !e.shiftKey) {
    e.preventDefault();
    undo();
  } else if (key === 'y' || key === 'z') {
    e.preventDefault();
    redo();
  }
}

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

  const undo = useCallback(() => runHistoryStep({
    entry: history.undo.at(-1), busyRef, setBusy, setHistory, drop,
    run: entry => entry.undo(), apply: undoApply, settle: undoSettle,
  }), [history, drop]);

  const redo = useCallback(() => runHistoryStep({
    entry: history.redo.at(-1), busyRef, setBusy, setHistory, drop,
    run: entry => entry.redo(), apply: redoApply, settle: redoSettle,
  }), [history, drop]);

  const onKeyDown = (e: KeyboardEvent<HTMLElement>) => handleUndoShortcut(e, undo, redo);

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
