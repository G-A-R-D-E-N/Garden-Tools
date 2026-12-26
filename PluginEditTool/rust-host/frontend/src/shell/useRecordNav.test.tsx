import { act, cleanup, fireEvent, renderHook } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { useRecordNav } from './useRecordNav';
import { useRecordOpening } from './useRecordOpening';
import type { NavEntry } from './recordNav';

const rec = (n: number, plugin = 'Fallout4.esm'): NavEntry => ({ formKey: `00000${n}:${plugin}`, title: `R${n}`, plugin });

function setup(initial: NavEntry | null, loaded: string[] | null = ['Fallout4.esm', 'Patch.esp']) {
  const calls = {
    selectTab: vi.fn(), openByFormKey: vi.fn(), notify: vi.fn(), fail: vi.fn(),
  };
  const tabs = new Set<string>();
  const hook = renderHook<ReturnType<typeof useRecordNav>, { current: NavEntry | null; session?: number }>(p => useRecordNav({
    current: p.current,
    hasTab: k => tabs.has(k),
    selectTab: calls.selectTab,
    openByFormKey: calls.openByFormKey,
    session: p.session ?? 0,
    loadedPlugins: loaded,
    profile: 'Default',
    notify: calls.notify,
    fail: calls.fail,
  }), { initialProps: { current: initial } });
  return { ...calls, tabs, hook };
}

beforeEach(() => localStorage.clear());
afterEach(cleanup);

describe('useRecordNav', () => {
  it('walks back and forward with Alt+Left and Alt+Right, reopening closed tabs', () => {
    const s = setup(rec(1));
    s.hook.rerender({ current: rec(2) });
    expect(s.hook.result.current.canBack).toBe(true);
    expect(s.hook.result.current.canForward).toBe(false);
    s.tabs.add(rec(1).formKey);
    fireEvent.keyDown(window, { key: 'ArrowLeft', altKey: true });
    expect(s.selectTab).toHaveBeenCalledWith(rec(1).formKey, rec(1).plugin);
    s.hook.rerender({ current: rec(1) });
    expect(s.hook.result.current.canForward).toBe(true);
    fireEvent.keyDown(window, { key: 'ArrowRight', altKey: true });
    expect(s.openByFormKey).toHaveBeenCalledWith(rec(2).formKey, 'Fallout4.esm');
  });

  it('navigates with mouse buttons 4 and 5', () => {
    const s = setup(rec(1));
    s.hook.rerender({ current: rec(2) });
    fireEvent.mouseUp(window, { button: 3 });
    expect(s.openByFormKey).toHaveBeenCalledWith(rec(1).formKey, 'Fallout4.esm');
    s.hook.rerender({ current: rec(1) });
    fireEvent.mouseUp(window, { button: 4 });
    expect(s.openByFormKey).toHaveBeenLastCalledWith(rec(2).formKey, 'Fallout4.esm');
    fireEvent.mouseUp(window, { button: 0 });
    expect(s.openByFormKey).toHaveBeenCalledTimes(2);
  });

  it('starts a fresh history when the plugins are reloaded, as xEdit does', () => {
    const s = setup(rec(1));
    s.hook.rerender({ current: rec(2) });
    expect(s.hook.result.current.canBack).toBe(true);
    s.hook.rerender({ current: rec(2), session: 1 });
    expect(s.hook.result.current.canBack).toBe(false);
    expect(s.hook.result.current.canForward).toBe(false);
    s.hook.rerender({ current: rec(3), session: 1 });
    expect(s.hook.result.current.canBack).toBe(true);
  });

  it('forgets the seeded record when the load closes its tab', () => {
    const hook = renderHook((p: { current: NavEntry; session: number; closedByLoad: string[] }) => useRecordNav({
      ...p, hasTab: () => false, selectTab: vi.fn(), openByFormKey: vi.fn(),
      loadedPlugins: null, profile: 'Default', notify: vi.fn(), fail: vi.fn(),
    }), { initialProps: { current: rec(1), session: 0, closedByLoad: [] as string[] } });
    hook.rerender({ current: rec(1), session: 1, closedByLoad: [] });
    hook.rerender({ current: rec(2), session: 1, closedByLoad: [rec(1).formKey] });
    expect(hook.result.current.canBack).toBe(false);
  });

  it('drops a record that no longer exists from the history when stepping to it', async () => {
    const s = setup(rec(1));
    s.hook.rerender({ current: rec(2) });
    s.hook.rerender({ current: rec(3) });
    s.openByFormKey.mockResolvedValueOnce(false);
    await act(async () => { fireEvent.keyDown(window, { key: 'ArrowLeft', altKey: true }); });
    expect(s.openByFormKey).toHaveBeenCalledWith(rec(2).formKey, 'Fallout4.esm');
    expect(s.hook.result.current.canForward).toBe(false);
    s.openByFormKey.mockResolvedValueOnce(true);
    fireEvent.keyDown(window, { key: 'ArrowLeft', altKey: true });
    expect(s.openByFormKey).toHaveBeenLastCalledWith(rec(1).formKey, 'Fallout4.esm');
  });

  it('does nothing at the ends of the history', () => {
    const s = setup(rec(1));
    fireEvent.keyDown(window, { key: 'ArrowLeft', altKey: true });
    fireEvent.keyDown(window, { key: 'ArrowRight', altKey: true });
    expect(s.openByFormKey).not.toHaveBeenCalled();
    expect(s.selectTab).not.toHaveBeenCalled();
  });

  it('sets a bookmark with Ctrl+digit and jumps with Alt+digit', () => {
    const s = setup(rec(3));
    fireEvent.keyDown(window, { key: '2', ctrlKey: true });
    expect(s.notify).toHaveBeenCalledWith('Bookmark 2 set to R3.');
    expect(JSON.parse(localStorage.getItem('fo4ide.bookmarks.Default')!)[1]).toEqual(rec(3));
    s.hook.rerender({ current: rec(4) });
    fireEvent.keyDown(window, { key: '2', altKey: true });
    expect(s.openByFormKey).toHaveBeenCalledWith(rec(3).formKey, 'Fallout4.esm');
  });

  it('leaves Alt+Shift+digit to the cell viewport', () => {
    const s = setup(rec(3));
    fireEvent.keyDown(window, { key: '!', code: 'Digit1', altKey: true, shiftKey: true });
    expect(s.fail).not.toHaveBeenCalled();
    expect(s.notify).not.toHaveBeenCalled();
    expect(s.openByFormKey).not.toHaveBeenCalled();
    expect(localStorage.getItem('fo4ide.bookmarks.Default')).toBeNull();
  });

  it('says so when the bookmarked plugin is not loaded (regression: silent failure)', () => {
    const s = setup(rec(5, 'Gone.esp'), ['Fallout4.esm']);
    fireEvent.keyDown(window, { key: '1', ctrlKey: true });
    fireEvent.keyDown(window, { key: '1', altKey: true });
    expect(s.fail).toHaveBeenCalledTimes(1);
    expect(s.fail.mock.calls[0][0]).toMatch(/Gone\.esp is not loaded/);
    expect(s.openByFormKey).not.toHaveBeenCalled();
  });

  it('reports an empty slot and a missing record, and ignores AltGr and slot 6', () => {
    const s = setup(null);
    fireEvent.keyDown(window, { key: '3', altKey: true });
    expect(s.fail.mock.calls[0][0]).toMatch(/Bookmark 3 is empty/);
    fireEvent.keyDown(window, { key: '3', ctrlKey: true });
    expect(s.fail.mock.calls[1][0]).toMatch(/Open a record/);
    fireEvent.keyDown(window, { key: '4', ctrlKey: true, altKey: true });
    fireEvent.keyDown(window, { key: '6', ctrlKey: true });
    expect(s.fail).toHaveBeenCalledTimes(2);
    expect(s.notify).not.toHaveBeenCalled();
  });
});

describe('useRecordOpening.openByFormKey', () => {
  const host = (json: string) => {
    Object.assign(window, { chrome: { webview: { hostObjects: { backend: { GetConflictMatrix: vi.fn(async () => json) } } } } });
  };
  afterEach(() => { Reflect.deleteProperty(window, 'chrome'); });

  it('answers false and reports the error when the backend has no such record', async () => {
    host('');
    const fail = vi.fn();
    const { result } = renderHook(() => useRecordOpening(fail));
    let found: boolean | undefined;
    await act(async () => { found = await result.current.openByFormKey('000009:Fallout4.esm', 'Fallout4.esm'); });
    expect(found).toBe(false);
    expect(fail).toHaveBeenCalledWith('No record for 000009:Fallout4.esm.');
  });

  it('answers true when the record opens', async () => {
    host(JSON.stringify({ FormKey: '000001:Fallout4.esm', EditorID: 'One', Winner: 'Fallout4.esm', Plugins: [] }));
    const { result } = renderHook(() => useRecordOpening(vi.fn()));
    let found: boolean | undefined;
    await act(async () => { found = await result.current.openByFormKey('000001:Fallout4.esm', 'Fallout4.esm'); });
    expect(found).toBe(true);
  });
});
