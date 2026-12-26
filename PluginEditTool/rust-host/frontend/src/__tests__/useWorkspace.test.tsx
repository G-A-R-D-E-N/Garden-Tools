import { act, cleanup, renderHook, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { useShellSearch } from '../shell/useShellSearch';

const HIT = { FormKey: '000800:Mod.esp', EditorID: 'Laser Gun', Type: 'WEAP', Plugin: 'Mod.esp' };

function setup(SearchRecords: (q: string, sig: string, regex: boolean) => Promise<string>) {
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { SearchRecords } } } });
  const setErrorStr = vi.fn();
  const copyMany = vi.fn(async () => true);
  const hook = renderHook(() => useShellSearch({
    loadOrderSummary: { TotalRecords: 1, PluginCount: 1, Plugins: ['Mod.esp'] }, setErrorStr, copyMany,
  }));
  return { hook, setErrorStr, copyMany };
}

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('workspace search hook', () => {
  it('debounces record searches, keeps selected hits across filters, and clears on short queries', async () => {
    const SearchRecords = vi.fn(async () => JSON.stringify([HIT]));
    const { hook } = setup(SearchRecords);
    act(() => hook.result.current.changeSearch('laser'));
    await waitFor(() => expect(hook.result.current.searchResults).toEqual([HIT]));
    expect(SearchRecords).toHaveBeenCalledWith('laser', '', false);

    act(() => hook.result.current.selectHit(HIT, 'plain'));
    expect(hook.result.current.recPicked).toEqual([HIT]);
    expect(hook.result.current.recDupes).toBe(false);

    act(() => hook.result.current.changeSearch('l'));
    expect(hook.result.current.searchResults).toBeNull();
    expect(hook.result.current.recHidden).toBe(1);
  });

  it('reports search RPC failures instead of showing stale results', async () => {
    const SearchRecords = vi.fn(async () => { throw new Error('backend offline'); });
    const { hook, setErrorStr } = setup(SearchRecords);
    act(() => hook.result.current.changeSearch('laser'));
    await waitFor(() => expect(hook.result.current.searchResults).toEqual([]));
    expect(setErrorStr).toHaveBeenCalledWith('Search failed: backend offline');
  });
});
