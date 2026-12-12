import { useEffect } from 'react';
import { act, cleanup, fireEvent, render, renderHook, screen, waitFor } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import { useUndoStack } from './useUndoStack';

afterEach(cleanup);

it('Detects: undo then redo do not restore the edited value, so Ctrl+Z and Ctrl+Y would revert or replay the wrong change', () => {
  let value = 'before';
  const { result } = renderHook(() => useUndoStack());

  act(() => {
    value = 'after';
    result.current.push({ label: 'rename', undo: () => { value = 'before'; }, redo: () => { value = 'after'; } });
  });
  act(() => result.current.undo());
  expect(value).toBe('before');
  expect(result.current.canRedo).toBe(true);

  act(() => result.current.redo());
  expect(value).toBe('after');
});

function Harness({ undo, redo }: { undo: () => void; redo: () => void }) {
  const { push, onKeyDown, scopeRef } = useUndoStack();
  useEffect(() => {
    push({ label: 'edit', undo, redo });
  }, [push, undo, redo]);
  return (
    <>
      <button type="button">Outside</button>
      <section ref={scopeRef} tabIndex={-1} aria-label="Editor" onKeyDown={onKeyDown}>
        <button type="button">Inside</button>
        <input aria-label="Name" />
        <select aria-label="Kind"><option>one</option></select>
        <div contentEditable suppressContentEditableWarning>notes</div>
      </section>
    </>
  );
}

it('Detects: Ctrl+Z pressed outside an editor screen still undoes the last edit, so changes happen while the user works elsewhere', () => {
  const undo = vi.fn();
  render(<Harness undo={undo} redo={vi.fn()} />);

  fireEvent.keyDown(screen.getByText('Outside'), { key: 'z', ctrlKey: true });
  expect(undo).not.toHaveBeenCalled();

  fireEvent.keyDown(screen.getByText('Inside'), { key: 'z', ctrlKey: true });
  expect(undo).toHaveBeenCalledOnce();
});

it('Detects: the editor screen does not take focus on open, so Ctrl+Z after opening a screen does nothing until a control is clicked', () => {
  render(<Harness undo={vi.fn()} redo={vi.fn()} />);
  expect(document.activeElement).toBe(screen.getByRole('region', { name: 'Editor' }));
});

it('Detects: Ctrl+Y does nothing after an undo, so the keyboard redo shortcut would be dead', () => {
  const redo = vi.fn();
  render(<Harness undo={vi.fn()} redo={redo} />);
  const inside = screen.getByText('Inside');

  fireEvent.keyDown(inside, { key: 'z', ctrlKey: true });
  fireEvent.keyDown(inside, { key: 'y', ctrlKey: true });
  expect(redo).toHaveBeenCalledOnce();
});

it('Detects: Ctrl+Shift+Z does nothing after an undo, so users who expect the common redo shortcut get no redo', () => {
  const redo = vi.fn();
  render(<Harness undo={vi.fn()} redo={redo} />);
  const inside = screen.getByText('Inside');

  fireEvent.keyDown(inside, { key: 'z', ctrlKey: true });
  fireEvent.keyDown(inside, { key: 'Z', ctrlKey: true, shiftKey: true });
  expect(redo).toHaveBeenCalledOnce();
});

it('Detects: Ctrl+Z pressed in a text box, a select or a rich-text field would undo the last plugin edit instead of that field', () => {
  const undo = vi.fn();
  render(<Harness undo={undo} redo={vi.fn()} />);

  fireEvent.keyDown(screen.getByLabelText('Name'), { key: 'z', ctrlKey: true });
  fireEvent.keyDown(screen.getByLabelText('Kind'), { key: 'z', ctrlKey: true });
  fireEvent.keyDown(screen.getByText('notes'), { key: 'z', ctrlKey: true });
  expect(undo).not.toHaveBeenCalled();
});

it('keeps undo history in place until the write succeeds and retains it on failure', async () => {
  let reject!: (reason: Error) => void;
  const pending = new Promise<void>((_, fail) => { reject = fail; });
  const undo = vi.fn(() => pending);
  const { result } = renderHook(() => useUndoStack());
  act(() => result.current.push({ label: 'edit', undo, redo: vi.fn() }));
  act(() => result.current.undo());
  expect(result.current.canRedo).toBe(false);
  await act(async () => reject(new Error('write failed')));
  expect(result.current.canUndo).toBe(true);
  expect(result.current.canRedo).toBe(false);
});

it('moves undo and redo history only after their writes complete', async () => {
  let finishUndo!: () => void;
  let finishRedo!: () => void;
  const undo = vi.fn(() => new Promise<void>(resolve => { finishUndo = resolve; }));
  const redo = vi.fn(() => new Promise<void>(resolve => { finishRedo = resolve; }));
  const { result } = renderHook(() => useUndoStack());
  act(() => result.current.push({ label: 'edit', undo, redo }));
  act(() => { result.current.undo(); result.current.undo(); });
  expect(undo).toHaveBeenCalledOnce();
  expect(result.current.canRedo).toBe(false);
  await act(async () => finishUndo());
  expect(result.current.canRedo).toBe(true);
  act(() => result.current.redo());
  expect(result.current.canUndo).toBe(false);
  await act(async () => finishRedo());
  expect(result.current.canUndo).toBe(true);
});

it('does not leave an already undone entry beneath a newer edit', async () => {
  let finish!: () => void;
  const undo = vi.fn(() => new Promise<void>(resolve => { finish = resolve; }));
  const newerUndo = vi.fn();
  const { result } = renderHook(() => useUndoStack());
  act(() => result.current.push({ label: 'first', undo, redo: vi.fn() }));
  act(() => result.current.undo());
  act(() => result.current.push({ label: 'second', undo: newerUndo, redo: vi.fn() }));
  await act(async () => finish());
  act(() => result.current.undo());
  expect(newerUndo).toHaveBeenCalledOnce();
  expect(result.current.canUndo).toBe(false);
});

it('Detects: an entry that refuses (returns false) is moved to the redo stack, so a refused undo could later be redone', async () => {
  const { result } = renderHook(() => useUndoStack());
  const lower = vi.fn();
  act(() => result.current.push({ label: 'lower', undo: lower, redo: vi.fn() }));
  act(() => result.current.push({ label: 'refusing', undo: async () => false, redo: vi.fn() }));
  expect(result.current.undoEntry?.label).toBe('refusing');
  act(() => result.current.undo());
  await waitFor(() => expect(result.current.undoEntry?.label).toBe('lower'));
  expect(result.current.canRedo).toBe(false);
  act(() => result.current.undo());
  expect(lower).toHaveBeenCalledOnce();
});

it('discards a synchronous refusal the same way and drop removes matching entries from both stacks', () => {
  const { result } = renderHook(() => useUndoStack());
  act(() => result.current.push({ label: 'a', scope: { plugin: 'P.esp', formKey: '1:P.esp' }, undo: () => false, redo: vi.fn() }));
  act(() => result.current.push({ label: 'b', scope: { plugin: 'Q.esp', formKey: '2:Q.esp' }, undo: vi.fn(), redo: vi.fn() }));
  act(() => result.current.undo());
  expect(result.current.redoEntry?.label).toBe('b');
  act(() => result.current.drop(entry => entry.scope?.plugin === 'Q.esp'));
  expect(result.current.canRedo).toBe(false);
  act(() => result.current.undo());
  expect(result.current.canUndo).toBe(false);
  expect(result.current.canRedo).toBe(false);
});
