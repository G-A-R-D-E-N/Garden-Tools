import { useCallback, useEffect, useRef, type Dispatch, type SetStateAction } from 'react';
import { useIsPaneActive } from '../../../shell/workbenchContext';
import { EMPTY_SELECTION } from './navmeshBuffers';
import { addVertex, type NavVertex } from './navmeshModel';
import { attachNavmeshOverlay, type ViewportSceneApi } from './navmeshOverlay';
import type { NavmeshController } from './navmeshShared';
import type { NavmeshDraft } from './useNavmeshDraft';

export type NavmeshOverlayHandle = ReturnType<typeof attachNavmeshOverlay>;

const isTyping = (t: EventTarget | null) =>
  t instanceof HTMLElement && (t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.tagName === 'SELECT' || t.isContentEditable);

export function useToggleShortcut(setActive: Dispatch<SetStateAction<boolean>>) {
  const paneActive = useIsPaneActive();
  useEffect(() => {
    if (!paneActive) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key.toLowerCase() !== 'e' || !e.ctrlKey || e.altKey || e.shiftKey || e.repeat || isTyping(e.target)) return;
      e.preventDefault();
      setActive(a => !a);
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [setActive, paneActive]);
}

function handleNavKey(e: KeyboardEvent, c: NavmeshController, clearSelection: () => void): boolean {
  const k = e.key.toLowerCase();
  if (k === 'delete') { if (!c.readOnly) c.deleteSelection(); return true; }
  if (k === 'escape') { clearSelection(); return true; }
  if (e.ctrlKey && k === 'd') return true;
  if (e.ctrlKey && k === 'z' && !e.shiftKey) { if (c.canUndo) c.undo(); return true; }
  if (e.ctrlKey && (k === 'y' || (k === 'z' && e.shiftKey))) { if (c.canRedo) c.redo(); return true; }
  return false;
}

export function useNavmeshOverlay({ controller, draft, fail, overlayRef }: {
  controller: NavmeshController;
  draft: NavmeshDraft;
  fail: (text: string) => void;
  overlayRef: { current: NavmeshOverlayHandle | null };
}) {
  const { liveRef, dragBaseRef, setModel, setModelState, setPast, setFuture, setSelection } = draft;
  const controllerRef = useRef(controller);
  // eslint-disable-next-line react-hooks/refs -- constraint: handlers must see the latest controller
  controllerRef.current = controller;
  const paneActive = useIsPaneActive();
  const paneActiveRef = useRef(paneActive);
  // eslint-disable-next-line react-hooks/refs -- constraint: the key handler must see the latest pane state
  paneActiveRef.current = paneActive;

  return useCallback((api: ViewportSceneApi) => {
    const handle = attachNavmeshOverlay(api, {
      state: () => liveRef.current,
      onSelect: s => { setSelection(s); liveRef.current = { ...liveRef.current, selection: s }; },
      onMove: (m, done) => {
        if (controllerRef.current.readOnly) return;
        if (!done) {
          if (!dragBaseRef.current) dragBaseRef.current = liveRef.current.model;
          liveRef.current = { ...liveRef.current, model: m };
          setModelState(m);
          return;
        }
        const base = dragBaseRef.current;
        dragBaseRef.current = null;
        if (base) { setPast(p => [...p, base]); setFuture([]); }
      },
      onAddVertex: (p: NavVertex) => {
        const m = liveRef.current.model;
        if (!m || controllerRef.current.readOnly) return;
        const r = addVertex(m, p);
        if (r.error !== undefined) { fail(r.error); return; }
        setModel(r.model);
        setSelection({ vertices: [r.index as number], triangles: [], edge: null });
      },
      onKey: e => {
        if (!paneActiveRef.current || !liveRef.current.active || isTyping(e.target)) return false;
        return handleNavKey(e, controllerRef.current, () => setSelection(EMPTY_SELECTION));
      },
    });
    overlayRef.current = handle;
    return () => { handle.dispose(); overlayRef.current = null; };
  }, [fail, liveRef, dragBaseRef, setModel, setModelState, setPast, setFuture, setSelection, overlayRef]);
}
