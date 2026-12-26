import { fireEvent, renderHook } from '@testing-library/react';
import type { ReactNode } from 'react';
import { describe, expect, it, vi } from 'vitest';
import { WorkbenchActiveContext } from '../../../shell/workbenchContext';
import { attachNavmeshOverlay, type ViewportSceneApi } from './navmeshOverlay';
import type { NavmeshController } from './navmeshShared';
import type { NavmeshDraft } from './useNavmeshDraft';
import { useNavmeshOverlay, useToggleShortcut } from './useNavmeshOverlay';

vi.mock('./navmeshOverlay', () => ({ attachNavmeshOverlay: vi.fn(() => ({ dispose: () => {} })) }));

describe('useToggleShortcut', () => {
  it.each([[true, 1], [false, 0]])('with the pane active=%s handles Ctrl+E %s times', (paneActive, times) => {
    const setActive = vi.fn();
    const wrapper = ({ children }: { children: ReactNode }) => (
      <WorkbenchActiveContext.Provider value={paneActive}>{children}</WorkbenchActiveContext.Provider>
    );
    renderHook(() => useToggleShortcut(setActive), { wrapper });
    fireEvent.keyDown(window, { key: 'e', ctrlKey: true });
    expect(setActive).toHaveBeenCalledTimes(times);
  });
});

describe('useNavmeshOverlay', () => {
  it('ignores drag, add and delete when the navmesh is view only', () => {
    const model = { vertices: [], triangles: [] };
    const controller = { readOnly: true, deleteSelection: vi.fn() };
    const draft = {
      liveRef: { current: { model, active: true } }, dragBaseRef: { current: null },
      setModel: vi.fn(), setModelState: vi.fn(), setPast: vi.fn(), setFuture: vi.fn(), setSelection: vi.fn(),
    };
    const { result } = renderHook(() => useNavmeshOverlay({
      controller: controller as unknown as NavmeshController, draft: draft as unknown as NavmeshDraft,
      fail: vi.fn(), overlayRef: { current: null },
    }));
    result.current({} as ViewportSceneApi);
    const handlers = vi.mocked(attachNavmeshOverlay).mock.calls[0][1];
    handlers.onMove(model, false);
    handlers.onAddVertex([0, 0, 0]);
    expect(handlers.onKey(new KeyboardEvent('keydown', { key: 'Delete' }))).toBe(true);
    expect(draft.setModelState).not.toHaveBeenCalled();
    expect(draft.setModel).not.toHaveBeenCalled();
    expect(controller.deleteSelection).not.toHaveBeenCalled();
  });
});
