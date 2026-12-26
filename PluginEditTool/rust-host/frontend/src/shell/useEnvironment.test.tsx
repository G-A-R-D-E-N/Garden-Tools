import { act, cleanup, renderHook, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { DialogProvider } from '../core/dialogs';
import { resetPreviews } from '../assetBrowser/preview/usePreviewQueue';
import { useEnvironment } from './useEnvironment';

vi.mock('../assetBrowser/preview/usePreviewQueue', async importOriginal => ({
  ...await importOriginal<object>(), resetPreviews: vi.fn(),
}));

const rows = JSON.stringify([{ Key: 'A.esm', Name: 'A.esm', Kind: 'plugin', FilePath: '', HasChildren: false, IsRecordNode: false }]);

function mount(appInterop: Record<string, unknown>, settings?: Record<string, unknown>) {
  const setErrorStr = vi.fn();
  vi.stubGlobal('chrome', { webview: { hostObjects: { appInterop, settings } } });
  const view = renderHook(
    () => useEnvironment({ setErrorStr, setProgress: vi.fn(), setStatus: vi.fn() }),
    { wrapper: DialogProvider },
  );
  return { ...view, setErrorStr };
}

afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

describe('useEnvironment load failures', () => {
  it('resets the model previews when a load succeeds', async () => {
    const { result } = mount({ GetPlugins: async () => '[]', LoadDataFolder: async () => ({ errors: [] }) });
    vi.mocked(resetPreviews).mockClear();

    await act(async () => { expect(await result.current.handleLoadEnv()).toBe(true); });

    expect(resetPreviews).toHaveBeenCalledTimes(1);
  });

  it('keeps the loaded plugins and reports a failed plugin refresh', async () => {
    const GetPlugins = vi.fn(async () => rows);
    const { result, setErrorStr } = mount({ GetPlugins, LoadDataFolder: async () => ({ errors: [] }) });
    await waitFor(() => expect(result.current.plugins).toHaveLength(1));

    GetPlugins.mockRejectedValueOnce(new Error('host gone'));
    await act(async () => { expect(await result.current.handleLoadEnv()).toBe(false); });

    expect(result.current.plugins).toHaveLength(1);
    expect(setErrorStr).toHaveBeenCalledWith('host gone');
  });

  it('clears the previous error banner when a new environment loads', async () => {
    const { result, setErrorStr } = mount({ GetPlugins: async () => '[]', LoadDataFolder: async () => ({ errors: [] }) });
    await waitFor(() => expect(setErrorStr).toHaveBeenCalledWith(''));
    setErrorStr.mockClear();

    await act(async () => { expect(await result.current.handleLoadEnv()).toBe(true); });

    expect(setErrorStr).toHaveBeenCalledWith('');
  });

  it('clears the banner before the plugin list arrives, so later notices survive', async () => {
    const GetPlugins = vi.fn(async () => '[]');
    const { result, setErrorStr } = mount({ GetPlugins, LoadDataFolder: async () => ({ errors: [] }) });
    await waitFor(() => expect(setErrorStr).toHaveBeenCalledWith(''));
    setErrorStr.mockClear();

    GetPlugins.mockImplementationOnce(() => new Promise<string>(() => undefined));
    act(() => { void result.current.handleLoadEnv(); });

    await waitFor(() => expect(GetPlugins).toHaveBeenCalledTimes(2));
    expect(setErrorStr).toHaveBeenCalledWith('');
  });

  it('ignores a second load while one is running', async () => {
    let finish: (value: { errors: string[] }) => void = () => undefined;
    const LoadDataFolder = vi.fn(() => new Promise<{ errors: string[] }>(resolve => { finish = resolve; }));
    const { result } = mount({ GetPlugins: async () => '[]', LoadDataFolder });

    await act(async () => {
      const first = result.current.handleLoadEnv();
      expect(await result.current.handleLoadEnv()).toBe(false);
      finish({ errors: [] });
      expect(await first).toBe(true);
    });

    expect(LoadDataFolder).toHaveBeenCalledTimes(1);
  });

  it('drops a plugin list that was read before a newer load', async () => {
    let finishOld: (json: string) => void = () => undefined;
    const GetPlugins = vi.fn(async () => rows)
      .mockImplementationOnce(() => new Promise<string>(resolve => { finishOld = resolve; }));
    const { result } = mount({ GetPlugins, LoadDataFolder: async () => ({ errors: [] }) });
    await waitFor(() => expect(GetPlugins).toHaveBeenCalledTimes(1));

    await act(async () => { expect(await result.current.handleLoadEnv()).toBe(true); });
    expect(result.current.plugins).toHaveLength(1);
    await act(async () => { finishOld('[]'); });

    expect(result.current.plugins).toHaveLength(1);
  });

  it('keeps quiet when a superseded plugin read fails', async () => {
    let failOld: (err: Error) => void = () => undefined;
    const GetPlugins = vi.fn(async () => rows)
      .mockImplementationOnce(() => new Promise<string>((_, reject) => { failOld = reject; }));
    const { result, setErrorStr } = mount({ GetPlugins, LoadDataFolder: async () => ({ errors: [] }) });
    await waitFor(() => expect(GetPlugins).toHaveBeenCalledTimes(1));

    await act(async () => { await result.current.handleLoadEnv(); });
    await act(async () => { failOld(new Error('startup read failed')); });

    expect(setErrorStr).not.toHaveBeenCalledWith('startup read failed');
    expect(result.current.plugins).toHaveLength(1);
  });

  it('does not load the data folder when saving the picked game folder fails', async () => {
    const LoadDataFolder = vi.fn();
    const SaveSettings = vi.fn(async () => 'Permission denied');
    const { result, setErrorStr } = mount(
      { GetPlugins: async () => '[]', LoadDataFolder },
      { BrowseFolder: async () => 'C:/Games/Fallout 4', SaveSettings },
    );

    await act(async () => { expect(await result.current.handleLoadVanillaFolder()).toBe(false); });

    expect(SaveSettings).toHaveBeenCalledTimes(1);
    expect(setErrorStr).toHaveBeenCalledWith('Permission denied');
    expect(LoadDataFolder).not.toHaveBeenCalled();
  });

  it('reports a failed MO2 profile open without loading the data folder', async () => {
    const LoadDataFolder = vi.fn();
    const { result, setErrorStr } = mount({
      GetPlugins: async () => '[]',
      LoadDataFolder,
      BrowseForMo2Folder: async () => 'C:/MO2',
      OpenMo2Profile: async () => { throw new Error('bad profile'); },
    });

    await act(async () => { expect(await result.current.handleLoadMo2()).toBe(false); });

    expect(setErrorStr).toHaveBeenCalledWith('bad profile');
    expect(LoadDataFolder).not.toHaveBeenCalled();
  });
});
