import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { DialogProvider } from '../core/dialogs';
import MainShell from './MainShell';
import { ONBOARDING_STORAGE_KEY } from './tourSteps';

const loadEnvironment = vi.fn<(discard?: boolean) => Promise<void>>(async () => {});
const browseForMo2Folder = vi.fn<() => Promise<string>>(async () => 'D:\\Games\\MO2');
const openMo2Profile = vi.fn<(path: string, discard?: boolean) => Promise<void>>(async () => {});
const browseFolder = vi.fn<(title: string, current: string) => Promise<string>>(async () => 'D:\\Steam\\steamapps\\common\\Fallout 4');
const getSettings = vi.fn<() => Promise<string>>(async () => JSON.stringify({
  Fallout4Path: 'C:\\Fallout 4',
  DataFolder: 'C:\\Fallout 4\\Data',
  Mo2InstancePath: 'D:\\Detected\\MO2',
}));
const saveSettings = vi.fn<(json: string) => Promise<string>>(async () => 'Settings saved.');
const detectToolLocations = vi.fn(async () => JSON.stringify({
  dataFolder: { detected: 'C:\\Fallout 4\\Data', effective: 'C:\\Fallout 4\\Data', exists: true, source: 'auto' },
  mo2Instance: { detected: 'D:\\Detected\\MO2', effective: 'D:\\Detected\\MO2', exists: true, source: 'auto' },
}));

beforeEach(() => {
  vi.clearAllMocks();
  localStorage.clear();
  localStorage.setItem(ONBOARDING_STORAGE_KEY, '1');
  vi.stubGlobal('chrome', {
    webview: {
      addEventListener: vi.fn(),
      removeEventListener: vi.fn(),
      hostObjects: {
        appInterop: {
          GetPlugins: vi.fn(async () => '[]'),
          GetMo2Status: vi.fn(async () => JSON.stringify({})),
          LoadDataFolder: loadEnvironment,
          BrowseForMo2Folder: browseForMo2Folder,
          OpenMo2Profile: openMo2Profile,
        },
        backend: {
          GetRecordTypeIndex: vi.fn(async () => '[]'),
          GetLoadOrderSummary: vi.fn(async () => JSON.stringify({ TotalRecords: 0, PluginCount: 0, Plugins: [] })),
        },
        settings: {
          GetSettings: getSettings,
          SaveSettings: saveSettings,
          BrowseFolder: browseFolder,
          DetectToolLocations: detectToolLocations,
        },
      },
    },
  });
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('Unified Load Game / Mods flow', () => {
  it('shows a single Load Game / Mods button instead of separate Load Env and Open MO2 buttons', () => {
    render(<DialogProvider><MainShell /></DialogProvider>);
    expect(screen.queryByRole('button', { name: 'Load Env' })).toBeNull();
    expect(screen.queryByRole('button', { name: 'Open MO2' })).toBeNull();
    expect(screen.getByRole('button', { name: 'Load Game / Mods' })).toBeTruthy();

    fireEvent.click(screen.getByRole('button', { name: 'Home' }));
    expect(screen.queryByRole('button', { name: 'Load Environment' })).toBeNull();
    expect(screen.queryByRole('button', { name: 'Open MO2' })).toBeNull();
    expect(screen.getByRole('button', { name: 'Load Game / Mods' })).toBeTruthy();
  });

  it('opens the unified Load Fallout 4 or Mods dialog and loads MO2 via folder picker or detected path', async () => {
    render(<DialogProvider><MainShell /></DialogProvider>);
    fireEvent.click(screen.getByRole('button', { name: 'Load Game / Mods' }));

    const dialog = await screen.findByRole('dialog', { name: 'Load Fallout 4 or Mods' });
    expect(within(dialog).getByText('Mod Organizer 2 (MO2) Folder')).toBeTruthy();
    expect(within(dialog).getByText('Vanilla Fallout 4 / Data Folder')).toBeTruthy();
    expect(await within(dialog).findByText(/D:\\Detected\\MO2/)).toBeTruthy();

    fireEvent.click(within(dialog).getByRole('button', { name: 'Pick MO2 Folder...' }));
    await waitFor(() => expect(browseForMo2Folder).toHaveBeenCalledTimes(1));
    await waitFor(() => expect(openMo2Profile).toHaveBeenCalledWith('D:\\Games\\MO2'));

    fireEvent.click(screen.getByRole('button', { name: 'Load Game / Mods' }));
    const dialog2 = await screen.findByRole('dialog', { name: 'Load Fallout 4 or Mods' });
    fireEvent.click(await within(dialog2).findByRole('button', { name: 'Use Detected MO2' }));
    await waitFor(() => expect(openMo2Profile).toHaveBeenCalledWith('D:\\Detected\\MO2'));
  });

  it('lets the user pick a vanilla Fallout 4 game or Data folder and saves settings before loading', async () => {
    render(<DialogProvider><MainShell /></DialogProvider>);
    fireEvent.click(screen.getByRole('button', { name: 'Load Game / Mods' }));

    const dialog = await screen.findByRole('dialog', { name: 'Load Fallout 4 or Mods' });
    fireEvent.click(within(dialog).getByRole('button', { name: 'Pick Game / Data Folder...' }));

    await waitFor(() => expect(browseFolder).toHaveBeenCalledTimes(1));
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    const saved = JSON.parse(saveSettings.mock.calls[0][0] as string) as { Fallout4Path: string; DataFolder: string };
    expect(saved.Fallout4Path).toBe('D:\\Steam\\steamapps\\common\\Fallout 4');
    expect(saved.DataFolder).toBe('D:\\Steam\\steamapps\\common\\Fallout 4\\Data');
    await waitFor(() => expect(loadEnvironment).toHaveBeenCalledTimes(1));
  });

  it('aborts loading and surfaces the error when SaveSettings returns a failure string', async () => {
    saveSettings.mockResolvedValueOnce('Save failed: permission denied');
    render(<DialogProvider><MainShell /></DialogProvider>);
    fireEvent.click(screen.getByRole('button', { name: 'Load Game / Mods' }));

    const dialog = await screen.findByRole('dialog', { name: 'Load Fallout 4 or Mods' });
    fireEvent.click(within(dialog).getByRole('button', { name: 'Pick Game / Data Folder...' }));

    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    expect(await screen.findByText('Save failed: permission denied')).toBeTruthy();
    expect(loadEnvironment).not.toHaveBeenCalled();
  });
});
