import { act, cleanup, fireEvent, render, screen, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import TopBar, { type TopBarProps } from './TopBar';
import { TOOL_CATEGORIES, TOP_MENU_ITEMS } from './shellNav';
import { emitPluginChanged } from '../panels/plugin/pluginChangedBus';

afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

function makeProps(overrides: Partial<TopBarProps> = {}): TopBarProps {
  return {
    activeView: 'records',
    openTabs: ['records'],
    settingsOpen: false,
    debugChecksOn: false,
    hasRecord: false,
    recordTitle: '',
    onSelectMenu: vi.fn(),
    onCloseTab: vi.fn(),
    onCloseRecord: vi.fn(),
    onOpenSettings: vi.fn(),
    onOpenHelp: vi.fn(),
    onToggleRail: vi.fn(),
    railVisible: true,
    onToggleChat: vi.fn(),
    chatVisible: false,
    isDark: true,
    onToggleTheme: vi.fn(),
    onSearch: vi.fn(async () => []),
    onOpenHit: vi.fn(),
    ...overrides,
  };
}

function escapeRegex(value: string): string {
  return value.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
}

describe('TopBar unsaved plugin indicator', () => {
  // Regression: nothing in the top bar said that plugin edits were still unsaved.
  it('counts the dirty plugins and clears once they are saved', async () => {
    const ListDirtyPlugins = vi.fn(async () => ({
      plugins: [{ name: 'A.esp', dirty: true }, { name: 'B.esp', dirty: false }],
    }));
    vi.stubGlobal('chrome', { webview: { hostObjects: { workspace: { ListDirtyPlugins } } } });
    render(<TopBar {...makeProps()} />);

    const indicator = await screen.findByTestId('topbar-dirty-indicator');
    expect(indicator.textContent).toBe('1 unsaved plugin');
    expect(indicator.getAttribute('title')).toBe('Not saved yet: A.esp');

    ListDirtyPlugins.mockResolvedValue({ plugins: [] });
    await act(async () => { emitPluginChanged({ Type: 'PluginChanged', Target: 'backend', Method: 'Save', Plugin: 'A.esp' }); });
    expect(screen.queryByTestId('topbar-dirty-indicator')).toBeNull();
  });
});

describe('TopBar studio launcher and workbench tabs', () => {
  it('groups tools into 5 categories in the Tools launcher and hides Debug Checks by default', () => {
    render(<TopBar {...makeProps()} />);
    expect(screen.queryByText('JD')).toBeNull();

    fireEvent.click(screen.getByRole('button', { name: 'Tools' }));
    const dialog = screen.getByRole('dialog', { name: 'FO4IDE tools launcher' });

    for (const cat of TOOL_CATEGORIES) {
      expect(within(dialog).getByText(cat.label)).toBeTruthy();
    }
    for (const item of TOP_MENU_ITEMS) {
      if (item.id === 'home' || item.id === 'settings') continue;
      const pattern = new RegExp(`^${escapeRegex(item.label)}`);
      if (item.requiresDebugChecks) {
        expect(within(dialog).queryByRole('button', { name: pattern })).toBeNull();
      } else {
        expect(within(dialog).getByRole('button', { name: pattern })).toBeTruthy();
      }
    }
  });

  it('shows Debug Checks in launcher when enabled and launches tools on click', () => {
    const onSelectMenu = vi.fn();
    render(<TopBar {...makeProps({ debugChecksOn: true, onSelectMenu })} />);

    for (const item of TOP_MENU_ITEMS) {
      if (item.id === 'home' || item.id === 'settings') continue;
      fireEvent.click(screen.getByRole('button', { name: 'Tools' }));
      const dialog = screen.getByRole('dialog', { name: 'FO4IDE tools launcher' });
      fireEvent.click(within(dialog).getByText(item.label));
      expect(onSelectMenu).toHaveBeenLastCalledWith(item.id);
    }
  });

  it('supports keyboard navigation across open workbench tabs and closing tabs', () => {
    const onCloseTab = vi.fn();
    render(<TopBar {...makeProps({ openTabs: ['records', 'nif', 'papyrus'], onCloseTab })} />);
    const nav = screen.getByRole('navigation', { name: 'FO4IDE workspaces' });
    const tabButtons = within(nav)
      .getAllByRole('button')
      .filter(btn => !btn.getAttribute('aria-label')?.startsWith('Close ') && btn.getAttribute('aria-label') !== 'Open tool launcher');

    expect(tabButtons.map(b => b.textContent?.trim())).toEqual(['Home', 'Records', 'NIF 3D', 'Papyrus']);

    tabButtons[0].focus();
    expect(document.activeElement).toBe(tabButtons[0]);

    fireEvent.keyDown(tabButtons[0], { key: 'ArrowRight' });
    expect(document.activeElement).toBe(tabButtons[1]);

    fireEvent.keyDown(tabButtons[1], { key: 'ArrowLeft' });
    expect(document.activeElement).toBe(tabButtons[0]);

    fireEvent.keyDown(tabButtons[0], { key: 'End' });
    expect(document.activeElement).toBe(tabButtons[tabButtons.length - 1]);

    fireEvent.keyDown(tabButtons[tabButtons.length - 1], { key: 'Home' });
    expect(document.activeElement).toBe(tabButtons[0]);

    fireEvent.click(within(nav).getByRole('button', { name: 'Close NIF 3D' }));
    expect(onCloseTab).toHaveBeenCalledWith('nif');
  });

  it('launches matching tools directly from Ctrl+K command search and preserves record utilities', () => {
    const onSelectMenu = vi.fn();
    const onOpenUpdates = vi.fn();
    const onDismissUpdate = vi.fn();
    const onToggleTheme = vi.fn();
    const onOpenSettings = vi.fn();
    const onToggleRail = vi.fn();
    const onOpenHelp = vi.fn();
    const onToggleChat = vi.fn();

    render(<TopBar {...makeProps({
      onSelectMenu,
      updateAvailableVersion: '2.5.0',
      onOpenUpdates,
      onDismissUpdate,
      onToggleTheme,
      onOpenSettings,
      onToggleRail,
      onOpenHelp,
      onToggleChat,
    })} />);

    const searchInput = screen.getByPlaceholderText('Search tools, records, fields, or formIDs...');
    fireEvent.keyDown(window, { key: 'k', ctrlKey: true });
    expect(document.activeElement).toBe(searchInput);

    fireEvent.change(searchInput, { target: { value: 'papyrus' } });
    fireEvent.keyDown(searchInput, { key: 'Enter' });
    expect(onSelectMenu).toHaveBeenCalledWith('papyrus');

    fireEvent.click(screen.getByRole('button', { name: /Update available: 2\.5\.0/ }));
    expect(onOpenUpdates).toHaveBeenCalledTimes(1);

    fireEvent.click(screen.getByRole('button', { name: 'Dismiss update notification' }));
    expect(onDismissUpdate).toHaveBeenCalledTimes(1);

    fireEvent.click(screen.getByRole('button', { name: 'Switch to light mode' }));
    expect(onToggleTheme).toHaveBeenCalledTimes(1);

    fireEvent.click(screen.getByRole('button', { name: 'Open Settings' }));
    expect(onOpenSettings).toHaveBeenCalledTimes(1);

    fireEvent.click(screen.getByRole('button', { name: 'Toggle detail rail' }));
    expect(onToggleRail).toHaveBeenCalledTimes(1);

    fireEvent.click(screen.getByRole('button', { name: 'Help' }));
    expect(onOpenHelp).toHaveBeenCalledTimes(1);

    fireEvent.click(screen.getByRole('button', { name: 'Toggle assistant' }));
    expect(onToggleChat).toHaveBeenCalledTimes(1);
  });
});

describe('TopBar record history buttons', () => {
  it('shows back and forward buttons that follow the enabled flags', () => {
    const onNavBack = vi.fn();
    const onNavForward = vi.fn();
    render(<TopBar {...makeProps({ onNavBack, onNavForward, canNavBack: true, canNavForward: false })} />);
    fireEvent.click(screen.getByRole('button', { name: 'Back to the previous record' }));
    expect(onNavBack).toHaveBeenCalledTimes(1);
    const forward = screen.getByRole('button', { name: 'Forward to the next record' }) as HTMLButtonElement;
    expect(forward.disabled).toBe(true);
    cleanup();
    render(<TopBar {...makeProps()} />);
    expect(screen.queryByRole('button', { name: 'Back to the previous record' })).toBeNull();
  });
});

describe('TopBar record search while the backend is slow', () => {
  it('says it is searching and a late reply does not reopen a closed dropdown', async () => {
    let finish: (hits: never[]) => void = () => {};
    const onSearch = vi.fn(() => new Promise<never[]>(resolve => { finish = resolve; }));
    render(<TopBar {...makeProps({ onSearch })} />);
    const searchInput = screen.getByPlaceholderText('Search tools, records, fields, or formIDs...');

    fireEvent.change(searchInput, { target: { value: 'zzqq' } });
    expect(screen.getByText('Searching records...')).toBeTruthy();

    await vi.waitFor(() => expect(onSearch).toHaveBeenCalledWith('zzqq'));
    fireEvent.keyDown(searchInput, { key: 'Escape' });
    expect(screen.queryByText('Searching records...')).toBeNull();

    await act(async () => { finish([]); });
    expect(screen.queryByText('No matching records.')).toBeNull();
  });
});
