import { act, renderHook } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { useCellPatch } from './useCellPatch';

const bridge = vi.hoisted(() => ({
  active: vi.fn<() => Promise<string>>(),
  create: vi.fn<(name: string) => Promise<string>>(async () => 'created'),
}));
vi.mock('../../core/backend', async original => ({
  ...await original<object>(),
  getBackend: () => ({ GetActivePlugins: bridge.active, CreatePlugin: bridge.create }),
  getCell: () => null,
}));

afterEach(() => localStorage.clear());

describe('useCellPatch ensurePatch', () => {
  it('adds the chosen patch again only when the load order has lost it', async () => {
    const { result } = renderHook(() => useCellPatch({
      cellKey: undefined, refRevision: 0, onChosen: vi.fn(), appendLog: vi.fn(), askForTarget: vi.fn(),
    }));
    act(() => result.current.adoptTarget('Patch.esp'));
    bridge.active.mockResolvedValue('[{"Name":"Patch.esp","Editable":true}]');
    await act(async () => { expect(await result.current.ensurePatch()).toBe('Patch.esp'); });
    expect(bridge.create).not.toHaveBeenCalled();
    bridge.active.mockResolvedValue('[]');
    await act(async () => { await result.current.ensurePatch(); });
    expect(bridge.create).toHaveBeenCalledExactlyOnceWith('Patch.esp');
  });

  it('refreshes the reference forms when a patch is chosen', async () => {
    const onChosen = vi.fn();
    const { result } = renderHook(() => useCellPatch({
      cellKey: undefined, refRevision: 0, onChosen, appendLog: vi.fn(),
      askForTarget: vi.fn(async () => ({ target: 'Patch.esp', extra: '' })),
    }));
    bridge.active.mockResolvedValue('[{"Name":"Patch.esp","Editable":true}]');
    await act(async () => { expect(await result.current.choosePatch()).toBe('Patch.esp'); });
    expect(onChosen).toHaveBeenCalledOnce();
  });
});

describe('useCellPatch choosePatch', () => {
  const loaded = '[{"Name":"First.esp","Editable":true},{"Name":"Second.esp","Editable":true}]';
  const hook = (askForTarget: Parameters<typeof useCellPatch>[0]['askForTarget']) => renderHook(() => useCellPatch({
    cellKey: undefined, refRevision: 0, onChosen: vi.fn(), appendLog: vi.fn(), askForTarget,
  }));

  it('chooses nothing on cancel and asks again before the next edit', async () => {
    bridge.create.mockClear();
    const ask = vi.fn(async () => null);
    const { result } = hook(ask);
    await act(async () => { expect(await result.current.choosePatch()).toBeNull(); });
    await act(async () => { expect(await result.current.ensurePatch()).toBeNull(); });
    expect(ask).toHaveBeenCalledTimes(2);
    expect(result.current.patchPlugin).toBe('');
    expect(localStorage.getItem('cell.gizmoPatch')).toBeNull();
    expect(bridge.create).not.toHaveBeenCalled();
  });

  it('ignores a slow open that resolves after another patch was chosen', async () => {
    let release: (value: string) => void = () => {};
    bridge.active.mockReset();
    bridge.active.mockImplementationOnce(() => new Promise<string>(resolve => { release = resolve; }));
    bridge.active.mockResolvedValue(loaded);
    const ask = vi.fn()
      .mockResolvedValueOnce({ target: 'First.esp', extra: '' })
      .mockResolvedValueOnce({ target: 'Second.esp', extra: '' });
    const { result } = hook(ask);
    let first: Promise<string | null> = Promise.resolve(null);
    act(() => { first = result.current.choosePatch(); });
    await vi.waitFor(() => expect(bridge.active).toHaveBeenCalledTimes(1));
    await act(async () => { expect(await result.current.choosePatch()).toBe('Second.esp'); });
    await act(async () => { release(loaded); expect(await first).toBeNull(); });
    expect(result.current.patchPlugin).toBe('Second.esp');
    expect(localStorage.getItem('cell.gizmoPatch')).toBe('Second.esp');
  });

  it('ignores a slow open that resolves after a new patch was adopted', async () => {
    let release: (value: string) => void = () => {};
    bridge.active.mockReset();
    bridge.active.mockImplementationOnce(() => new Promise<string>(resolve => { release = resolve; }));
    const { result } = hook(vi.fn(async () => ({ target: 'First.esp', extra: '' })));
    let first: Promise<string | null> = Promise.resolve(null);
    act(() => { first = result.current.choosePatch(); });
    await vi.waitFor(() => expect(bridge.active).toHaveBeenCalledTimes(1));
    act(() => result.current.adoptTarget('New.esp'));
    await act(async () => { release(loaded); expect(await first).toBeNull(); });
    expect(result.current.patchPlugin).toBe('New.esp');
    expect(localStorage.getItem('cell.gizmoPatch')).toBe('New.esp');
  });
});

describe('useCellPatch default target', () => {
  const order = JSON.stringify([
    { Name: 'Fallout4.esm', Kind: 'master' }, { Name: 'Flagged.esp', Kind: 'master' },
    { Name: 'First.esp', Kind: 'plugin' }, { Name: 'Town.esp', Kind: 'plugin' },
  ]);

  it.each([
    ['the plugin that owns the cell', '000800:town.esp', 'Town.esp'],
    ['CellEdits.esp, not another mod, when the cell owner is a game master', '000800:Fallout4.esm', 'CellEdits.esp'],
    ['CellEdits.esp when the owner is a master-flagged ESP', '000800:Flagged.esp', 'CellEdits.esp'],
  ])('offers %s', async (_case, cellKey, expected) => {
    bridge.active.mockReset();
    bridge.active.mockResolvedValue(order);
    const ask = vi.fn(async () => null);
    const { result } = renderHook(() => useCellPatch({
      cellKey, refRevision: 0, onChosen: vi.fn(), appendLog: vi.fn(), askForTarget: ask,
    }));
    await act(async () => { await result.current.choosePatch(); });
    expect(ask).toHaveBeenCalledWith(expect.objectContaining({ defaultTarget: expected }));
  });
});
