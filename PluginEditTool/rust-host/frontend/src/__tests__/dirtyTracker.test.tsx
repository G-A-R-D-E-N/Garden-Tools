import { act, cleanup, renderHook } from '@testing-library/react';
import type { KeyboardEvent } from 'react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { useUndoStack } from '../Editors/useUndoStack';

afterEach(cleanup);

const key = (over: Partial<KeyboardEvent<HTMLElement>>): KeyboardEvent<HTMLElement> => ({
  key: 'z', ctrlKey: false, metaKey: false, altKey: false, shiftKey: false,
  target: document.body, preventDefault: vi.fn(), ...over,
} as unknown as KeyboardEvent<HTMLElement>);

describe('undo stack reset and keyboard modifiers', () => {
  it('reset clears both stacks so a discarded editor cannot undo or redo old edits', () => {
    const undo = vi.fn();
    const { result } = renderHook(() => useUndoStack());
    act(() => result.current.push({ label: 'first', undo, redo: vi.fn() }));
    act(() => result.current.undo());
    expect(result.current.canUndo).toBe(false);
    expect(result.current.canRedo).toBe(true);
    act(() => result.current.reset());
    expect(result.current.canUndo).toBe(false);
    expect(result.current.canRedo).toBe(false);
    expect(result.current.undoEntry).toBeUndefined();
    expect(result.current.redoEntry).toBeUndefined();
    act(() => result.current.undo());
    expect(undo).toHaveBeenCalledOnce();
  });

  it('ignores Alt-modified shortcuts while Cmd+Z and Cmd+Shift+Z undo and redo', () => {
    const undo = vi.fn();
    const redo = vi.fn();
    const { result } = renderHook(() => useUndoStack());
    act(() => result.current.push({ label: 'edit', undo, redo }));
    act(() => result.current.onKeyDown(key({ altKey: true })));
    expect(undo).not.toHaveBeenCalled();
    act(() => result.current.onKeyDown(key({ metaKey: true })));
    expect(undo).toHaveBeenCalledOnce();
    act(() => result.current.onKeyDown(key({ key: 'Z', metaKey: true, shiftKey: true })));
    expect(redo).toHaveBeenCalledOnce();
  });
});
