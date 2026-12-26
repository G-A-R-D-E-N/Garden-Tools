import { useEffect, useRef, type RefObject } from 'react';
import type { ConflictFieldRow, ConflictMatrix, ElementActions } from '../../core/backend';
import { back, recordHotkey, type RecordHotkey, type useRecordActions } from './recordActions';
import { errorText, readOnlyReason, type RecordUndo } from './RecordViewModel';
import { isEditableTarget, undoRedoKey } from '../cell/patch/useCellUndoShortcuts';
import { useIsPaneActive } from '../../shell/workbenchContext';
import type { Menu } from './useRecordViewState';

export interface HotkeyContext {
  matrix: ConflictMatrix;
  plugin: string;
  winnerIdx: number;
  writable: boolean[];
  actions: ReturnType<typeof useRecordActions>;
  openMenu: (m: Menu) => void;
  setNotice: (notice: { kind: string; text: string }) => void;
  setStatus: (status: string) => void;
  writeField: (r: ConflictFieldRow, col: number, value: string) => Promise<void>;
}

type ElementKey = Exclude<RecordHotkey, 'copy' | 'cut' | 'paste' | 'save'>;

async function elementKey(
  { matrix, actions, openMenu, setStatus }: HotkeyContext,
  key: ElementKey, r: ConflictFieldRow, col: number, cell: HTMLElement,
) {
  const b = back();
  if (!b) return;
  let acts: ElementActions;
  try { acts = JSON.parse(await b.DescribeElement(matrix.Plugins[col], matrix.FormKey, r.Field)); }
  catch (e) { setStatus('Could not read element actions: ' + errorText(e)); return; }
  const verb = { remove: 'remove', add: 'add', up: 'move up', down: 'move down' } as const;
  if (key === 'remove' && !acts.canRemove && acts.canClear) { await actions.elementAction('clear', r, col); return; }
  const ok = key === 'remove' ? acts.canRemove : key === 'add' ? acts.canAdd : key === 'up' ? acts.canMoveUp : acts.canMoveDown;
  if (!ok) { setStatus(`Cannot ${verb[key]} here: not a list entry, or ${matrix.Plugins[col]} is read-only.`); return; }
  if (key === 'add' && acts.templates.length > 1) {
    const box = cell.getBoundingClientRect();
    openMenu({ x: box.left, y: box.bottom, row: r, col });
    return;
  }
  await actions.elementAction(key, r, col, key === 'add' ? acts.templates[0] : '');
}

async function cutOrPaste({ setStatus, writeField }: HotkeyContext, key: 'cut' | 'paste', r: ConflictFieldRow, col: number) {
  const clip = navigator.clipboard;
  if (key === 'cut') {
    const value = r.Values[col] ?? '';
    if (value === '') return;
    if (!clip?.writeText) { setStatus('Cut needs clipboard access: the value was left in place.'); return; }
    try { await clip.writeText(value); }
    catch (err) { setStatus(`Cut failed: the clipboard refused the value (${errorText(err)}). The value was left in place.`); return; }
    await writeField(r, col, '');
    return;
  }
  if (!clip?.readText) { setStatus('Paste needs clipboard access.'); return; }
  let text: string;
  try { text = await clip.readText(); }
  catch (err) { setStatus(`Paste failed: the clipboard could not be read (${errorText(err)}).`); return; }
  if (text) await writeField(r, col, text);
}

function hotkeyCell(e: KeyboardEvent, matrix: ConflictMatrix) {
  const cellEl = e.target instanceof Element ? e.target.closest<HTMLElement>('td[data-col]') : null;
  const jumpId = cellEl?.closest('tr')?.getAttribute('data-jump') ?? '';
  const r = jumpId.startsWith('field:') ? matrix.Rows.find(x => x.Field === jumpId.slice('field:'.length)) : undefined;
  return { cellEl, r, col: Number(cellEl?.dataset.col) };
}

function handleRecordHotkey(e: KeyboardEvent, context: HotkeyContext) {
  const { matrix, plugin, winnerIdx, writable, actions, setNotice } = context;
  const key = recordHotkey(e);
  if (!key) return;
  const { cellEl, r, col } = hotkeyCell(e, matrix);
  if (key === 'save') {
    e.preventDefault();
    const own = matrix.Plugins.indexOf(plugin);
    void actions.savePlugin(r ? col : own >= 0 ? own : winnerIdx);
    return;
  }
  if (!r || !cellEl) return;
  if (key === 'copy') {
    if (window.getSelection()?.toString()) return;
    e.preventDefault();
    actions.copyText('value', r.Values[col] ?? '');
    return;
  }
  if (key === 'cut' || key === 'paste') {
    const ro = readOnlyReason(r, col, matrix.Plugins[col], writable[col]);
    if (ro) { setNotice(ro); return; }
    if (r.HasChildren) return;
    e.preventDefault();
    void cutOrPaste(context, key, r, col);
    return;
  }
  e.preventDefault();
  void elementKey(context, key, r, col, cellEl);
}

export function useRecordHotkeys(context: HotkeyContext, { rootRef, undoRef, modalOpen }: {
  rootRef: RefObject<HTMLDivElement | null>;
  undoRef: RefObject<RecordUndo>;
  modalOpen: boolean;
}) {
  const paneActive = useIsPaneActive();
  const onHotkey = (e: KeyboardEvent) => handleRecordHotkey(e, context);
  const hotkeyRef = useRef(onHotkey);
  useEffect(() => { hotkeyRef.current = onHotkey; });

  useEffect(() => {
    if (!paneActive || modalOpen) return;
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.defaultPrevented || isEditableTarget(e.target) || document.querySelector('[role="dialog"]')) return;
      const inside = e.target === document.body || (e.target instanceof Node && rootRef.current?.contains(e.target));
      if (!inside) return;
      const kind = undoRedoKey(e);
      if (!kind) { hotkeyRef.current(e); return; }
      e.preventDefault();
      if (kind === 'undo') undoRef.current.undo();
      else undoRef.current.redo();
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [paneActive, modalOpen, rootRef, undoRef]);
}
