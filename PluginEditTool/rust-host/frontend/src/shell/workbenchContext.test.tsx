import { cleanup, fireEvent, render } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { WorkbenchActiveContext } from './workbenchContext';
import { useCellUndoShortcuts } from '../panels/cell/patch/useCellUndoShortcuts';

afterEach(() => { cleanup(); });

function UndoHarness({ onUndo, onRedo }: { onUndo: () => void; onRedo: () => void }) {
  useCellUndoShortcuts(onUndo, onRedo);
  return <div>harness</div>;
}

describe('WorkbenchActiveContext key isolation', () => {
  it('suppresses Cell undo/redo shortcuts while tab is inactive and restores them when active', () => {
    const onUndo = vi.fn();
    const onRedo = vi.fn();
    const { rerender } = render(
      <WorkbenchActiveContext.Provider value={false}>
        <UndoHarness onUndo={onUndo} onRedo={onRedo} />
      </WorkbenchActiveContext.Provider>,
    );

    fireEvent.keyDown(window, { key: 'z', ctrlKey: true });
    fireEvent.keyDown(window, { key: 'y', ctrlKey: true });
    expect(onUndo).not.toHaveBeenCalled();
    expect(onRedo).not.toHaveBeenCalled();

    rerender(
      <WorkbenchActiveContext.Provider value={true}>
        <UndoHarness onUndo={onUndo} onRedo={onRedo} />
      </WorkbenchActiveContext.Provider>,
    );

    fireEvent.keyDown(window, { key: 'z', ctrlKey: true });
    expect(onUndo).toHaveBeenCalledTimes(1);
  });
});
