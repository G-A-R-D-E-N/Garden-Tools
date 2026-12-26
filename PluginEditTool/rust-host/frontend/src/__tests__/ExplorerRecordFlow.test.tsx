import { act, cleanup, renderHook, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { useRecordOpening } from '../shell/useRecordOpening';

const MATRIX = (formKey: string, editorId: string) => JSON.stringify({
  FormKey: formKey, EditorID: editorId, Type: 'WEAP', Winner: 'A.esp', Plugins: ['A.esp'], Rows: [], Level: '',
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('useRecordOpening record flow', () => {
  it('opens records from search hits, keeps each tab, and selects a neighbour when the active tab closes', async () => {
    const GetConflictMatrix = vi.fn(async (formKey: string) =>
      formKey === '000001:A.esp' ? MATRIX('000001:A.esp', 'Laser') : MATRIX('000002:A.esp', 'Plasma'));
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { GetConflictMatrix } } } });
    const { result } = renderHook(() => useRecordOpening(vi.fn()));

    await act(async () => {
      await result.current.openHit({ FormKey: '000001:A.esp', EditorID: 'Laser', Type: 'WEAP', Plugin: 'A.esp' });
    });
    await act(async () => {
      await result.current.openHit({ FormKey: '000002:A.esp', EditorID: 'Plasma', Type: 'WEAP', Plugin: 'A.esp' });
    });
    expect(result.current.openRecords.map(record => record.matrix.FormKey)).toEqual(['000001:A.esp', '000002:A.esp']);
    expect(result.current.activeKey).toBe('000002:A.esp');

    act(() => result.current.closeRecordTab('000002:A.esp'));
    expect(result.current.openRecords.map(record => record.matrix.FormKey)).toEqual(['000001:A.esp']);
    expect(result.current.activeKey).toBe('000001:A.esp');
    act(() => result.current.closeRecordTab('000001:A.esp'));
    expect(result.current.activeKey).toBe('');
    expect(result.current.openRecords).toEqual([]);
  });

  // Regression: opening a form key from a second plugin replaced the first plugin's tab.
  it('keeps one tab per plugin for the same form key and reuses one when no plugin is named', async () => {
    const GetConflictMatrix = vi.fn(async (formKey: string) => MATRIX(formKey, 'Laser'));
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { GetConflictMatrix } } } });
    const { result } = renderHook(() => useRecordOpening(vi.fn()));
    for (const Plugin of ['A.esp', 'B.esp']) {
      await act(async () => {
        await result.current.openHit({ FormKey: '000001:A.esp', EditorID: 'Laser', Type: 'WEAP', Plugin });
      });
    }
    expect(result.current.openRecords.map(record => record.plugin)).toEqual(['A.esp', 'B.esp']);
    expect(result.current.openRecord?.plugin).toBe('B.esp');

    await act(async () => { await result.current.openByFormKey('000001:A.esp', ''); });
    expect(result.current.openRecords).toHaveLength(2);
    expect(result.current.openRecord?.plugin).toBe('B.esp');

    act(() => result.current.closeRecordTab(result.current.activeKey));
    expect(result.current.openRecords.map(record => record.plugin)).toEqual(['A.esp']);
    expect(result.current.openRecord?.plugin).toBe('A.esp');
  });

  it('re-reads every open tab after a new environment loads and closes tabs whose record is gone', async () => {
    const GetConflictMatrix = vi.fn(async (formKey: string) => MATRIX(formKey, 'Old'));
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { GetConflictMatrix } } } });
    const { result, rerender } = renderHook(({ session }) => useRecordOpening(vi.fn(), session), { initialProps: { session: 0 } });
    for (const formKey of ['000001:A.esp', '000002:A.esp']) {
      await act(async () => {
        await result.current.openHit({ FormKey: formKey, EditorID: 'Old', Type: 'WEAP', Plugin: 'A.esp' });
      });
    }

    GetConflictMatrix.mockImplementation(async formKey => (formKey === '000001:A.esp' ? MATRIX(formKey, 'New') : ''));
    rerender({ session: 1 });

    await waitFor(() => expect(result.current.openRecords.map(record => record.matrix.EditorID)).toEqual(['New']));
    expect(result.current.activeKey).toBe('000001:A.esp');
  });

  it('closes tabs and names each one, after any load warning, when their re-read fails', async () => {
    const GetConflictMatrix = vi.fn(async (formKey: string) => MATRIX(formKey, 'Old'));
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { GetConflictMatrix } } } });
    let shown = '';
    const setError = (next: string | ((prev: string) => string)) => { shown = typeof next === 'function' ? next(shown) : next; };
    const { result, rerender } = renderHook(({ session }) => useRecordOpening(setError, session), { initialProps: { session: 0 } });
    for (const formKey of ['000001:A.esp', '000002:A.esp']) {
      await act(async () => {
        await result.current.openHit({ FormKey: formKey, EditorID: 'Old', Type: 'WEAP', Plugin: 'A.esp' });
      });
    }

    shown = '1 plugin was skipped.';
    GetConflictMatrix.mockRejectedValue(new Error('not loaded'));
    rerender({ session: 1 });

    await waitFor(() => expect(result.current.openRecords).toEqual([]));
    expect(shown).toBe('1 plugin was skipped. Closed 000001:A.esp: not loaded Closed 000002:A.esp: not loaded');
    expect(result.current.closedByLoad).toEqual(['000001:A.esp', '000002:A.esp']);
  });

  it('ignores the re-read of an earlier load when a second load happens first', async () => {
    const GetConflictMatrix = vi.fn(async (formKey: string) => MATRIX(formKey, 'Old'));
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { GetConflictMatrix } } } });
    const { result, rerender } = renderHook(({ session }) => useRecordOpening(vi.fn(), session), { initialProps: { session: 0 } });
    await act(async () => {
      await result.current.openHit({ FormKey: '000001:A.esp', EditorID: 'Old', Type: 'WEAP', Plugin: 'A.esp' });
    });

    let resolveFirst!: (json: string) => void;
    GetConflictMatrix
      .mockImplementationOnce(() => new Promise<string>(resolve => { resolveFirst = resolve; }))
      .mockImplementationOnce(async formKey => MATRIX(formKey, 'Second'));
    rerender({ session: 1 });
    rerender({ session: 2 });
    await waitFor(() => expect(result.current.openRecords[0].matrix.EditorID).toBe('Second'));
    await act(async () => { resolveFirst(''); });
    expect(result.current.openRecords.map(record => record.matrix.EditorID)).toEqual(['Second']);
  });

  it('still reports a tab it closed when a second load starts before the other tabs are re-read', async () => {
    const GetConflictMatrix = vi.fn(async (formKey: string) => MATRIX(formKey, 'Old'));
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { GetConflictMatrix } } } });
    const { result, rerender } = renderHook(({ session }) => useRecordOpening(vi.fn(), session), { initialProps: { session: 0 } });
    for (const formKey of ['000001:A.esp', '000002:A.esp']) {
      await act(async () => {
        await result.current.openHit({ FormKey: formKey, EditorID: 'Old', Type: 'WEAP', Plugin: 'A.esp' });
      });
    }

    let resolveSecond!: (json: string) => void;
    GetConflictMatrix
      .mockImplementationOnce(async () => '')
      .mockImplementationOnce(() => new Promise<string>(resolve => { resolveSecond = resolve; }));
    rerender({ session: 1 });
    await waitFor(() => expect(result.current.openRecords).toHaveLength(1));
    rerender({ session: 2 });
    await act(async () => { resolveSecond(''); });

    await waitFor(() => expect(result.current.closedByLoad).toEqual(['000001:A.esp']));
    expect(result.current.openRecords.map(record => record.matrix.FormKey)).toEqual(['000002:A.esp']);
  });

  it('reports when a hit has no record and when the host bridge is missing', async () => {
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { GetConflictMatrix: vi.fn(async () => '') } } } });
    const setError = vi.fn();
    const { result } = renderHook(() => useRecordOpening(setError));
    await act(async () => {
      await result.current.openHit({ FormKey: '000009:A.esp', EditorID: '', Type: 'WEAP', Plugin: 'A.esp' });
    });
    expect(setError).toHaveBeenCalledWith('No record for 000009:A.esp.');
    expect(result.current.openRecords).toEqual([]);

    vi.unstubAllGlobals();
    const missing = vi.fn();
    const { result: noHost } = renderHook(() => useRecordOpening(missing));
    await act(async () => {
      await noHost.current.openRecordInView('A.esp', {
        Key: 'Laser', ConflictStatus: 0, IsRecordNode: true, HasChildren: false, FilePath: '',
      });
    });
    expect(missing).toHaveBeenCalledWith('Record bridge unavailable.');
  });
});
