import { act, cleanup, fireEvent, renderHook, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import { DialogProvider } from '../core/dialogs';
import { useMainShellController } from './useMainShellController';

beforeEach(() => {
  localStorage.clear();
  localStorage.setItem('fo4ide.onboarding.v1.done', '1');
  vi.stubGlobal('chrome', { webview: { addEventListener: vi.fn(), removeEventListener: vi.fn(), hostObjects: { backend: {
    GetConflictMatrix: vi.fn(async (FormKey: string) => JSON.stringify({
      FormKey, EditorID: 'Weapon', Type: 'WEAP', Winner: 'A.esp', Plugins: ['A.esp'], Rows: [], Level: '',
    })),
  } } } });
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

it('stays on the current view when a record tab closes', async () => {
  const { result } = renderHook(() => useMainShellController(), { wrapper: DialogProvider });
  for (const FormKey of ['000001:A.esp', '000002:A.esp']) {
    await act(async () => {
      await result.current.openHit({ FormKey, EditorID: 'Weapon', Type: 'WEAP', Plugin: 'A.esp' });
    });
  }
  act(() => result.current.s.handleSelectMenu('papyrus'));

  act(() => result.current.rec.closeRecordTab('000002:A.esp'));
  expect(result.current.rec.activeKey).toBe('000001:A.esp');
  expect(result.current.s.activeView).toBe('papyrus');
});

it('jumps to a bookmark on its own plugin when a sibling tab has the same FormKey (catches the sibling tab being selected)', async () => {
  localStorage.setItem('fo4ide.bookmarks.default', JSON.stringify([{ formKey: '000001:A.esp', title: 'Weapon', plugin: 'B.esp' }]));
  const { result } = renderHook(() => useMainShellController(), { wrapper: DialogProvider });
  await act(async () => {
    await result.current.openHit({ FormKey: '000001:A.esp', EditorID: 'Weapon', Type: 'WEAP', Plugin: 'A.esp' });
  });
  act(() => { fireEvent.keyDown(window, { key: '1', altKey: true }); });
  await waitFor(() => expect(result.current.rec.openRecord?.plugin).toBe('B.esp'));
  expect(result.current.rec.openRecords).toHaveLength(2);
});

it('refetches a surviving tab matrix after a plugin closes (catches discarded edits still shown in the cached matrix)', async () => {
  let winner = 'A.esp';
  vi.stubGlobal('chrome', { webview: { addEventListener: vi.fn(), removeEventListener: vi.fn(), hostObjects: { backend: {
    GetConflictMatrix: vi.fn(async (FormKey: string) => JSON.stringify({
      FormKey, EditorID: 'Weapon', Type: 'WEAP', Winner: winner, Plugins: ['A.esp'], Rows: [], Level: '',
    })),
  } } } });
  const { result } = renderHook(() => useMainShellController(), { wrapper: DialogProvider });
  await act(async () => {
    await result.current.openHit({ FormKey: '000001:A.esp', EditorID: 'Weapon', Type: 'WEAP', Plugin: 'A.esp' });
  });
  winner = 'B.esp';
  await act(async () => { await result.current.rec.refreshMatrices(['000001:A.esp']); });
  expect(result.current.rec.openRecord?.matrix.Winner).toBe('B.esp');
});

it('keeps a batch refresh for one tab when another tab reloads before it returns', async () => {
  let winner = 'A.esp';
  const held: Array<() => void> = [];
  let holding = false;
  vi.stubGlobal('chrome', { webview: { addEventListener: vi.fn(), removeEventListener: vi.fn(), hostObjects: { backend: {
    GetConflictMatrix: vi.fn(async (FormKey: string) => {
      const reply = JSON.stringify({ FormKey, EditorID: 'Weapon', Type: 'WEAP', Winner: winner, Plugins: ['A.esp'], Rows: [], Level: '' });
      if (holding) await new Promise<void>(release => held.push(release));
      return reply;
    }),
  } } } });
  const { result } = renderHook(() => useMainShellController(), { wrapper: DialogProvider });
  for (const FormKey of ['000001:A.esp', '000002:A.esp']) {
    await act(async () => {
      await result.current.openHit({ FormKey, EditorID: 'Weapon', Type: 'WEAP', Plugin: 'A.esp' });
    });
  }
  winner = 'B.esp';
  holding = true;
  let batch = Promise.resolve();
  let single = Promise.resolve();
  act(() => { batch = result.current.rec.refreshMatrices(['000001:A.esp', '000002:A.esp']); });
  act(() => { single = result.current.rec.refreshMatrices(['000001:A.esp']); });
  await act(async () => { held.forEach(release => release()); await Promise.all([batch, single]); });
  expect(result.current.rec.openRecords.map(r => r.matrix.Winner)).toEqual(['B.esp', 'B.esp']);
});
