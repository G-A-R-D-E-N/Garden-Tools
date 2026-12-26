import { act, cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import PluginTargetDialog from './PluginTargetDialog';

const hosts = (active: () => Promise<string>, plugins: () => Promise<string>) => {
  (window as unknown as { chrome: unknown }).chrome = {
    webview: { hostObjects: { backend: { GetActivePlugins: active }, cell: { GetPlugins: plugins } } },
  };
};
const settle = () => act(async () => { await vi.advanceTimersByTimeAsync(1600); });

afterEach(() => {
  cleanup();
  vi.useRealTimers();
  delete (window as unknown as { chrome?: unknown }).chrome;
});

describe('PluginTargetDialog load order', () => {
  it.each([
    ['plain names', '["Fallout4.esm","Patch.esp"]'],
    ['Key nodes', '[{"Key":"Fallout4.esm"},{"Key":"Patch.esp"}]'],
  ])('falls back to the cell plugin list (%s) when GetActivePlugins stalls', async (_shape, list) => {
    vi.useFakeTimers();
    hosts(() => new Promise<string>(() => {}), async () => list);
    render(<PluginTargetDialog request={{ title: 'Pick' }} onResolve={() => {}} />);
    await settle();
    expect(screen.getByText('Fallout4.esm')).toBeTruthy();
    expect(screen.getByText('Patch.esp')).toBeTruthy();
    expect(screen.queryByText(/No plugins are loaded/)).toBeNull();
  });

  it('leaves no timeout timer behind once the active list answers', async () => {
    vi.useFakeTimers();
    hosts(async () => JSON.stringify([{ Name: 'Fallout4.esm', Kind: 'master', LoadOrder: 0, Editable: false }]),
      async () => '[]');
    render(<PluginTargetDialog request={{ title: 'Pick' }} onResolve={() => {}} />);
    await act(async () => { await vi.advanceTimersByTimeAsync(0); });
    expect(screen.getByText('Fallout4.esm')).toBeTruthy();
    expect(vi.getTimerCount()).toBe(0);
  });
});

describe('PluginTargetDialog active file', () => {
  it('preselects and marks the active file when it is in the load order', async () => {
    localStorage.setItem('fo4ide.activeFile', 'patch.esp');
    hosts(async () => JSON.stringify([
      { Name: 'Fallout4.esm', Kind: 'master', LoadOrder: 0, Editable: false },
      { Name: 'Patch.esp', Kind: 'plugin', LoadOrder: 1, Editable: true },
    ]), async () => '[]');
    const onResolve = vi.fn();
    render(<PluginTargetDialog request={{ title: 'Pick', defaultTarget: 'Fallout4.esm' }} onResolve={onResolve} />);
    expect(await screen.findByText('active')).toBeTruthy();
    fireEvent.keyDown(screen.getByRole('dialog'), { key: 'Enter' });
    expect(onResolve).toHaveBeenCalledWith({ target: 'Patch.esp', extra: '' });
    localStorage.clear();
  });

  it('keeps the default target when the active file is read-only', async () => {
    localStorage.setItem('fo4ide.activeFile', 'Fallout4.esm');
    hosts(async () => JSON.stringify([
      { Name: 'Fallout4.esm', Kind: 'master', LoadOrder: 0, Editable: false },
      { Name: 'Patch.esp', Kind: 'plugin', LoadOrder: 1, Editable: true },
    ]), async () => '[]');
    const onResolve = vi.fn();
    render(<PluginTargetDialog request={{ title: 'Pick', defaultTarget: 'Patch.esp' }} onResolve={onResolve} />);
    expect(await screen.findByText('active')).toBeTruthy();
    fireEvent.keyDown(screen.getByRole('dialog'), { key: 'Enter' });
    expect(onResolve).toHaveBeenCalledWith({ target: 'Patch.esp', extra: '' });
    localStorage.clear();
  });
});

describe('PluginTargetDialog new file name', () => {
  it.each([
    [undefined, 'NewPlugin'],
    ['ConflictPatch', 'ConflictPatch'],
  ])('suggests %s as %s', (defaultNewName, suggested) => {
    hosts(async () => '[]', async () => '[]');
    const onResolve = vi.fn();
    render(<PluginTargetDialog request={{ title: 'Pick', defaultNewName }} onResolve={onResolve} />);
    fireEvent.click(screen.getByText('<new file.esp>'));
    fireEvent.keyDown(screen.getByRole('dialog'), { key: 'Enter' });
    expect(onResolve).toHaveBeenCalledWith({ target: `${suggested}.esp`, extra: '' });
  });
});

describe('PluginTargetDialog master target', () => {
  it('writes nothing when a master is declined, writes once it is accepted, and never asks for a new file', async () => {
    hosts(async () => JSON.stringify([
      { Name: 'Other.esm', Kind: 'master', LoadOrder: 0, Editable: true },
      { Name: 'Flagged.esp', Kind: 'master', LoadOrder: 1, Editable: true },
      { Name: 'LightMaster.esp', Kind: 'light', Master: true, LoadOrder: 2, Editable: true },
    ]), async () => '[]');
    const ask = vi.spyOn(window, 'confirm').mockReturnValue(false);
    const write = vi.fn();
    render(<PluginTargetDialog request={{ title: 'Pick', confirmLabel: 'Save into' }} onResolve={write} />);
    fireEvent.click(await screen.findByText('Other.esm'));
    fireEvent.click(screen.getByRole('button', { name: 'Save into' }));
    fireEvent.doubleClick(screen.getByText('Flagged.esp'));
    fireEvent.doubleClick(screen.getByText('LightMaster.esp'));
    expect(ask).toHaveBeenCalledTimes(3);
    expect(write).not.toHaveBeenCalled();

    ask.mockReturnValue(true);
    fireEvent.click(screen.getByText('Other.esm'));
    fireEvent.click(screen.getByRole('button', { name: 'Save into' }));
    expect(write).toHaveBeenCalledExactlyOnceWith({ target: 'Other.esm', extra: '' });

    ask.mockClear();
    fireEvent.click(screen.getByText('<new file.esl>'));
    fireEvent.click(screen.getByRole('button', { name: 'Save into' }));
    expect(write).toHaveBeenLastCalledWith({ target: 'NewPlugin.esl', extra: '' });
    expect(ask).not.toHaveBeenCalled();
    ask.mockRestore();
  });
});
