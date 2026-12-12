import { beforeEach, describe, expect, it, vi, afterEach } from 'vitest';
import { ACTIVE_FILE_KEY, getActiveFile, isNewPlugin, pruneActiveFile, setActiveFile, subscribeActiveFile, withActiveFile } from './activeFile';
import { parseStartupFilter, parseStartupView, resetStartupViewForTest, takeStartupFilter, takeStartupView } from './startupOptions';
import { act, cleanup, render, screen, waitFor, fireEvent } from '@testing-library/react';
import { emitPluginChanged } from '../panels/plugin/pluginChangedBus';
import { useEffect, useRef } from 'react';
import { DialogProvider } from './dialogs';
import PluginTargetDialog from './PluginTargetDialog';
import { useDialogs } from './useDialogs';
import ActiveFileChip from '../Shell/ActiveFileChip';
import MainShell from '../Shell/MainShell';

describe('activeFile', () => {
  const loaded = [
    { Name: 'Fallout4.esm', Editable: false },
    { Name: 'Patch.esp', Editable: true },
  ];

  beforeEach(() => { localStorage.clear(); });

  describe('active file store', () => {
    it('stores, reads, clears and notifies', () => {
      const seen = vi.fn();
      const off = subscribeActiveFile(seen);
      expect(getActiveFile()).toBeNull();
      setActiveFile('Patch.esp');
      expect(getActiveFile()).toBe('Patch.esp');
      expect(localStorage.getItem(ACTIVE_FILE_KEY)).toBe('Patch.esp');
      setActiveFile(null);
      expect(getActiveFile()).toBeNull();
      expect(seen).toHaveBeenCalledTimes(2);
      off();
      setActiveFile('Patch.esp');
      expect(seen).toHaveBeenCalledTimes(2);
    });

    it('keeps an editable loaded plugin, ignoring case', () => {
      setActiveFile('patch.ESP');
      pruneActiveFile(loaded);
      expect(getActiveFile()).toBe('patch.ESP');
    });

    it.each([
      ['is no longer loaded', 'Gone.esp'],
      ['is a read-only game plugin', 'Fallout4.esm'],
    ])('clears the active file when it %s', (_why, name) => {
      setActiveFile(name);
      pruneActiveFile(loaded);
      expect(getActiveFile()).toBeNull();
    });

    it('does not clear the active file while the load order is still empty', () => {
      setActiveFile('Patch.esp');
      pruneActiveFile([]);
      expect(getActiveFile()).toBe('Patch.esp');
    });
  });

  describe('active file as the default target', () => {
    it('replaces the caller default and leaves the request alone when unset', () => {
      const request = { title: 'Save into', defaultTarget: 'CellEdits.esp' };
      expect(withActiveFile(request)).toBe(request);
      setActiveFile('Patch.esp');
      expect(withActiveFile(request)).toEqual({ title: 'Save into', defaultTarget: 'Patch.esp' });
      expect(withActiveFile({ title: 'No default' }).defaultTarget).toBe('Patch.esp');
    });

    it('knows which names would create a new plugin', () => {
      expect(isNewPlugin(loaded, 'Fresh.esp')).toBe(true);
      expect(isNewPlugin(loaded, 'PATCH.esp')).toBe(false);
    });
  });
});

describe('startupOptions', () => {
  beforeEach(() => {
    resetStartupViewForTest();
    window.history.replaceState(null, '', '/');
  });

  describe('startup view option', () => {
    it.each([
      ['#/main', null],
      ['#/main?t=abc', null],
      ['#/main?t=abc&view=conflicts', 'conflicts'],
      ['#/main?view=conflicts', 'conflicts'],
      ['#/main?view=other', null],
    ])('parses %s', (hash, view) => {
      expect(parseStartupView(hash)).toBe(view);
    });

    it('is read once, removed from the address and keeps the other parameters', () => {
      window.history.replaceState(null, '', '/#/main?t=abc&view=conflicts');
      expect(takeStartupView()).toBe('conflicts');
      expect(window.location.hash).toBe('#/main?t=abc');
      expect(takeStartupView()).toBe('conflicts');
    });

    it('reads the filter spec, percent-decoded, and removes it with the view from the address', () => {
      expect(parseStartupFilter('#/main?t=abc&filter=signature%3DNPC_%2CWEAP%3Bplugin%3DA.esp')).toBe('signature=NPC_,WEAP;plugin=A.esp');
      expect(parseStartupFilter('#/main?t=abc')).toBeNull();
      expect(parseStartupFilter('#/main?filter=')).toBeNull();
      window.history.replaceState(null, '', '/#/main?t=abc&view=conflicts&filter=preset%3Dcleaning');
      expect(takeStartupFilter()).toBe('preset=cleaning');
      expect(window.location.hash).toBe('#/main?t=abc');
      expect(takeStartupFilter()).toBe('preset=cleaning');
      expect(takeStartupView()).toBe('conflicts');
    });

    it('leaves a plain address untouched', () => {
      window.history.replaceState(null, '', '/#/main?t=abc');
      expect(takeStartupView()).toBeNull();
      expect(window.location.hash).toBe('#/main?t=abc');
    });
  });
});

describe('PluginTargetDialog', () => {
  const plugins = JSON.stringify([
    { Name: 'Fallout4.esm', Kind: 'master', LoadOrder: 0, Editable: false },
    { Name: 'Patch.esp', Kind: 'plugin', LoadOrder: 1, Editable: true },
    { Name: 'Other.esp', Kind: 'plugin', LoadOrder: 2, Editable: true },
  ]);

  beforeEach(() => {
    localStorage.clear();
    (window as unknown as { chrome: unknown }).chrome = {
      webview: { hostObjects: { backend: { GetActivePlugins: async () => plugins }, cell: { GetPlugins: async () => '[]' } } },
    };
  });

  afterEach(() => {
    cleanup();
    delete (window as unknown as { chrome?: unknown }).chrome;
  });

  function Opener() {
    const { pickPlugin } = useDialogs();
    const latest = useRef(pickPlugin);
    useEffect(() => { void latest.current({ title: 'Save into', defaultTarget: 'Other.esp' }); }, []);
    return null;
  }

  const selectedRow = () => document.querySelector('.ptd-row.selected .ptd-row-name')?.textContent;

  describe('PluginTargetDialog and the active file', () => {
    it('opens on the active file instead of the caller default', async () => {
      setActiveFile('Patch.esp');
      render(<DialogProvider><Opener /></DialogProvider>);
      await screen.findByText('Fallout4.esm');
      expect(selectedRow()).toBe('Patch.esp');
    });

    it('opens on the caller default when no file is active', async () => {
      render(<DialogProvider><Opener /></DialogProvider>);
      await screen.findByText('Fallout4.esm');
      expect(selectedRow()).toBe('Other.esp');
    });

    it('warns that a name outside the load order creates a new plugin and that the active file is bypassed', async () => {
      setActiveFile('Patch.esp');
      render(<PluginTargetDialog request={{ title: 'Pick', defaultTarget: 'Fresh.esp' }} onResolve={() => {}} />);
      const warning = await screen.findByRole('alert');
      expect(warning.textContent).toContain('Fresh.esp is not in the load order, so this creates a new plugin');
      expect(warning.textContent).toContain('not go to the active file Patch.esp');
    });

    it('does not warn for a plugin that is already loaded', async () => {
      render(<PluginTargetDialog request={{ title: 'Pick', defaultTarget: 'Patch.esp' }} onResolve={() => {}} />);
      await screen.findByText('Fallout4.esm');
      await waitFor(() => expect(screen.queryByRole('alert')).toBeNull());
    });
  });
});

describe('ActiveFileChip', () => {
  const plugins = JSON.stringify([
    { Name: 'Fallout4.esm', Kind: 'master', LoadOrder: 0, Editable: false },
    { Name: 'Patch.esp', Kind: 'plugin', LoadOrder: 1, Editable: true },
  ]);

  beforeEach(() => {
    localStorage.clear();
    (window as unknown as { chrome: unknown }).chrome = {
      webview: { hostObjects: { backend: { GetActivePlugins: async () => plugins } } },
    };
  });

  afterEach(() => {
    cleanup();
    delete (window as unknown as { chrome?: unknown }).chrome;
  });

  describe('ActiveFileChip', () => {
    it('shows no active file, then lists only editable plugins and sets the choice', async () => {
      render(<ActiveFileChip />);
      fireEvent.click(screen.getByRole('button', { name: /No active file/ }));
      expect(await screen.findByRole('option', { name: 'Patch.esp' })).toBeTruthy();
      expect(screen.queryByRole('option', { name: 'Fallout4.esm' })).toBeNull();
      fireEvent.click(screen.getByRole('option', { name: 'Patch.esp' }));
      expect(getActiveFile()).toBe('Patch.esp');
      expect(screen.getByRole('button', { name: /Patch\.esp/ })).toBeTruthy();
    });

    it('clears the active file from the menu', async () => {
      setActiveFile('Patch.esp');
      render(<ActiveFileChip />);
      fireEvent.click(screen.getByRole('button', { name: /Patch\.esp/ }));
      fireEvent.click(await screen.findByText('Clear active file'));
      expect(getActiveFile()).toBeNull();
    });

    it('ignores a slow load that finishes after a newer one', async () => {
      let releaseOld: (value: string) => void = () => undefined;
      const calls = [
        new Promise<string>(resolve => { releaseOld = resolve; }),
        Promise.resolve(plugins),
      ];
      (window as unknown as { chrome: unknown }).chrome = {
        webview: { hostObjects: { backend: { GetActivePlugins: () => calls.shift() ?? Promise.resolve(plugins) } } },
      };
      setActiveFile('Patch.esp');
      render(<ActiveFileChip />);
      act(() => emitPluginChanged({ Type: 'PluginChanged', Target: 'plugin', Method: 'Save', Plugin: 'Patch.esp' }));
      await act(async () => { await Promise.resolve(); });
      await act(async () => { releaseOld(JSON.stringify([{ Name: 'Fallout4.esm', Editable: false }])); await Promise.resolve(); });
      expect(getActiveFile()).toBe('Patch.esp');
    });

    it('drops an active file that is no longer an editable loaded plugin', async () => {
      setActiveFile('Gone.esp');
      render(<ActiveFileChip />);
      await waitFor(() => expect(getActiveFile()).toBeNull());
      expect(screen.getByRole('button', { name: /No active file/ })).toBeTruthy();
    });
  });
});

describe('MainShell', () => {
  const conflict = {
    FormKey: '000801:Master.esm', EditorID: 'RecA', Type: 'WEAP', Winner: 'Later.esp',
    Plugins: ['Master.esm', 'Later.esp'], InvolvesMod: false,
  };

  beforeEach(() => {
    resetStartupViewForTest();
    localStorage.clear();
    localStorage.setItem('fo4ide.onboarding.v1.done', '1');
    vi.stubGlobal('chrome', { webview: {
      addEventListener: vi.fn(),
      removeEventListener: vi.fn(),
      hostObjects: { backend: {
        GetConflicts: vi.fn(async () => JSON.stringify([conflict])),
        GetEditablePlugins: vi.fn(async () => '[]'),
        GetActivePlugins: vi.fn(async () => '[]'),
      } },
    } });
  });

  afterEach(() => {
    cleanup();
    vi.unstubAllGlobals();
    window.history.replaceState(null, '', '/');
  });

  describe('MainShell startup view', () => {
    it('opens on the conflicts list when the address carries view=conflicts', async () => {
      window.history.replaceState(null, '', '/#/main?view=conflicts');
      render(<DialogProvider><MainShell /></DialogProvider>);
      expect(await screen.findByRole('checkbox', { name: 'RecA' })).toBeTruthy();
      expect(window.location.hash).toBe('#/main');
    });

    it('lets an explicit filter win over view=conflicts', async () => {
      window.history.replaceState(null, '', '/#/main?view=conflicts&filter=preset%3Dcleaning');
      render(<DialogProvider><MainShell /></DialogProvider>);
      expect(await screen.findByRole('button', { name: 'Remove Filter' })).toBeTruthy();
      expect(screen.queryByRole('checkbox', { name: 'RecA' })).toBeNull();
    });

    it('opens on the file tree without the option', async () => {
      window.history.replaceState(null, '', '/#/main');
      render(<DialogProvider><MainShell /></DialogProvider>);
      await screen.findAllByText(/Records/i);
      expect(screen.queryByRole('checkbox', { name: 'RecA' })).toBeNull();
    });
  });
});
