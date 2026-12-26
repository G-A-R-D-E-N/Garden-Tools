import { cleanup, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import App from './App';

const pluginRow = {
  Key: 'PluginA.esp',
  Name: 'PluginA.esp',
  Kind: 'plugin',
  FilePath: '',
  HasChildren: false,
  IsRecordNode: false,
};

function stubHostBridge() {
  const hostObjects = {
    appInterop: {
      GetPlugins: vi.fn(async () => JSON.stringify([pluginRow])),
      GetMo2Status: vi.fn(async () => JSON.stringify({
        loaded: true, profile: 'Default', dataFolder: 'C:/FO4/Data', stale: false,
      })),
      RefreshTree: vi.fn(async () => '[]'),
    },
    backend: {
      GetRecordTypeIndex: vi.fn(async () => '[]'),
      GetLoadOrderSummary: vi.fn(async () => JSON.stringify({
        PluginCount: 1, TotalRecords: 0, Plugins: ['PluginA.esp'],
      })),
      GetEditablePlugins: vi.fn(async () => '[]'),
      GetConflicts: vi.fn(async () => '[]'),
      SearchRecords: vi.fn(async () => '[]'),
      GetChildren: vi.fn(async () => '[]'),
    },
    records: {
      GetSchemaTables: vi.fn(async () => '{}'),
    },
    settings: {
      GetSettings: vi.fn(async () => JSON.stringify({ AutoCheckUpdates: false })),
    },
  };
  vi.stubGlobal('chrome', {
    webview: {
      addEventListener: vi.fn(),
      removeEventListener: vi.fn(),
      hostObjects,
    },
  });
  return hostObjects;
}

beforeEach(() => {
  localStorage.clear();
  localStorage.setItem('fo4ide.onboarding.v1.done', '1');
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
  window.location.hash = '';
});

describe('classic App mount', () => {
  it('mounts the shell through the mocked host bridge and loads plugin data', async () => {
    const hosts = stubHostBridge();
    window.location.hash = '#/';
    render(<App />);

    expect(await screen.findByRole('navigation', { name: 'FO4IDE workspaces' })).toBeTruthy();
    expect((await screen.findAllByText('PluginA.esp')).length).toBeGreaterThan(0);
    expect(window.location.hash).toBe('#/main');
    expect(hosts.appInterop.GetPlugins).toHaveBeenCalled();
    await waitFor(() => expect(hosts.backend.GetRecordTypeIndex).toHaveBeenCalled());
    expect(hosts.backend.GetLoadOrderSummary).toHaveBeenCalled();
  });
});
