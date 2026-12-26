import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { DialogProvider } from '../core/dialogs';
import MainShell from './MainShell';
import { WELCOME_STORAGE_KEY } from './community';
import { ONBOARDING_STORAGE_KEY, TOUR_STEPS } from './tourSteps';
import { setAppLanguage } from '../i18n';

vi.mock('../panels/cell/CellPanel', () => ({ default: () => <div data-testid="panel-cell">Cell Viewer</div> }));
vi.mock('../panels/nif/NifPanel', () => ({ default: () => <div data-testid="panel-nif">NIF 3D</div> }));
vi.mock('../panels/papyrus/PapyrusPanel', () => ({ default: () => <div data-testid="panel-papyrus">Papyrus</div> }));
vi.mock('../panels/archive/ArchivePanel', () => ({ default: () => <div data-testid="panel-archive">Archives</div> }));
vi.mock('../panels/save/SaveCleanerPanel', () => ({ default: () => <div data-testid="panel-save-cleaner">Save Cleaner</div> }));
vi.mock('./SettingsModal', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-settings"><button onClick={onClose}>Close Settings</button></div> }));

beforeEach(() => {
  vi.clearAllMocks();
  localStorage.clear();
  setAppLanguage('en');
  localStorage.clear();
  vi.stubGlobal('chrome', {
    webview: {
      addEventListener: vi.fn(),
      removeEventListener: vi.fn(),
      hostObjects: {
        appInterop: {
          GetPlugins: vi.fn(async () => '[]'),
          GetMo2Status: vi.fn(async () => JSON.stringify({})),
        },
        backend: {
          GetRecordTypeIndex: vi.fn(async () => '[]'),
          GetLoadOrderSummary: vi.fn(async () => JSON.stringify({ TotalRecords: 0, PluginCount: 0, Plugins: [] })),
        },
      },
    },
  });
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('first-run welcome popup', () => {
  // Regression: popup and tour open together, Escape skips both, or the popup returns on every launch.
  it('comes before the tour, stays closed once dismissed and reopens from the home page', async () => {
    localStorage.removeItem(WELCOME_STORAGE_KEY);
    render(<DialogProvider><MainShell /></DialogProvider>);

    const welcome = await screen.findByRole('dialog', { name: 'Welcome to FO4IDE' });
    // Focusing a button at the bottom would open a tall popup scrolled past its title.
    expect(document.activeElement).toBe(welcome);
    expect(fireEvent.mouseDown(welcome.parentElement!)).toBe(false);
    fireEvent.keyDown(welcome, { key: 'Tab', shiftKey: true });
    expect(document.activeElement).toBe(within(welcome).getByRole('button', { name: 'Get started' }));
    const reachedWindow = vi.fn();
    window.addEventListener('keydown', reachedWindow);
    fireEvent.keyDown(welcome, { key: 'k', ctrlKey: true });
    window.removeEventListener('keydown', reachedWindow);
    expect(reachedWindow).not.toHaveBeenCalled();
    expect(screen.queryByRole('dialog', { name: 'FO4IDE guided walkthrough' })).toBeNull();

    fireEvent.keyDown(document.activeElement!, { key: 'Escape' });
    expect(screen.queryByRole('dialog', { name: 'Welcome to FO4IDE' })).toBeNull();
    expect(localStorage.getItem(WELCOME_STORAGE_KEY)).toBe('1');
    expect(localStorage.getItem(ONBOARDING_STORAGE_KEY)).toBeNull();

    const tour = await screen.findByRole('dialog', { name: 'FO4IDE guided walkthrough' });
    fireEvent.keyDown(tour, { key: 'Escape' });
    fireEvent.click(screen.getByRole('button', { name: 'About FO4IDE' }));
    const again = screen.getByRole('dialog', { name: 'Welcome to FO4IDE' });
    fireEvent.click(within(again).getByRole('button', { name: 'Get started' }));
    expect(screen.queryByRole('dialog', { name: 'Welcome to FO4IDE' })).toBeNull();
  });
});

describe('First-time setup wizard', () => {
  it('opens automatically on first launch as an accessible modal, walks through all steps, and persists completion', async () => {
    render(<DialogProvider><MainShell /></DialogProvider>);

    const tour = await screen.findByRole('dialog', { name: 'FO4IDE guided walkthrough' });
    expect(tour.getAttribute('aria-modal')).toBe('true');
    expect(tour.contains(document.activeElement)).toBe(true);
    expect(within(tour).getByText(`Step 1 of ${TOUR_STEPS.length}`)).toBeTruthy();
    expect(within(tour).getByText('Welcome to FO4IDE: First-Time Setup')).toBeTruthy();

    for (let i = 0; i < TOUR_STEPS.length - 1; i++) {
      fireEvent.click(within(tour).getByRole('button', { name: 'Next' }));
    }

    expect(within(tour).getByText(`Step ${TOUR_STEPS.length} of ${TOUR_STEPS.length}`)).toBeTruthy();

    fireEvent.click(within(tour).getByRole('button', { name: 'Back' }));
    expect(within(tour).getByText(`Step ${TOUR_STEPS.length - 1} of ${TOUR_STEPS.length}`)).toBeTruthy();
    fireEvent.click(within(tour).getByRole('button', { name: 'Next' }));

    fireEvent.click(within(tour).getByRole('button', { name: 'Finish' }));
    expect(screen.queryByRole('dialog', { name: 'FO4IDE guided walkthrough' })).toBeNull();
    expect(localStorage.getItem(ONBOARDING_STORAGE_KEY)).toBe('1');
  });

  it('does not auto-open after completion, can be replayed from Help, and restores focus on close', async () => {
    localStorage.setItem(ONBOARDING_STORAGE_KEY, '1');
    render(<DialogProvider><MainShell /></DialogProvider>);
    expect(screen.queryByRole('dialog', { name: 'FO4IDE guided walkthrough' })).toBeNull();

    fireEvent.click(screen.getByRole('button', { name: 'Help' }));
    const replayBtn = screen.getByRole('button', { name: 'Start Guided Walkthrough' });
    replayBtn.focus();
    fireEvent.click(replayBtn);

    const tour = await screen.findByRole('dialog', { name: 'FO4IDE guided walkthrough' });
    expect(tour.contains(document.activeElement)).toBe(true);
    expect(within(tour).getByText(`Step 1 of ${TOUR_STEPS.length}`)).toBeTruthy();

    fireEvent.click(within(tour).getByRole('button', { name: 'Skip tour' }));
    expect(screen.queryByRole('dialog', { name: 'FO4IDE guided walkthrough' })).toBeNull();
  });

  it('does not dismiss onboarding when pressing Escape to close Settings opened from the final step', async () => {
    render(<DialogProvider><MainShell /></DialogProvider>);
    const tour = await screen.findByRole('dialog', { name: 'FO4IDE guided walkthrough' });

    for (let i = 0; i < TOUR_STEPS.length - 1; i++) {
      fireEvent.click(within(tour).getByRole('button', { name: 'Next' }));
    }
    fireEvent.click(within(tour).getByRole('button', { name: 'Open Settings' }));
    expect(await screen.findByTestId('panel-settings')).toBeTruthy();

    fireEvent.keyDown(window, { key: 'Escape' });
    fireEvent.click(screen.getByRole('button', { name: 'Close Settings' }));
    expect(screen.getByRole('dialog', { name: 'FO4IDE guided walkthrough' })).toBeTruthy();
    expect(localStorage.getItem(ONBOARDING_STORAGE_KEY)).toBeNull();
  });

  it('translates headings, step pills, feature descriptions, and workspace cards when switching language on Step 1', async () => {
    render(<DialogProvider><MainShell /></DialogProvider>);
    const tour = await screen.findByRole('dialog', { name: 'FO4IDE guided walkthrough' });

    const picker = within(tour).getByRole('combobox', { name: 'Language' });
    fireEvent.change(picker, { target: { value: 'de' } });

    expect(await within(tour).findByText('Willkommen bei FO4IDE: Ersteinrichtung')).toBeTruthy();
    expect(within(tour).getByText('Spiel & Mods')).toBeTruthy();
    expect(localStorage.getItem('fo4ide.language')).toBe('de');
    expect(document.documentElement.lang).toBe('de');

    fireEvent.click(within(tour).getByRole('button', { name: 'Weiter' }));
    expect(within(tour).getByText('Sofortsuche in der gesamten Ladereihenfolge')).toBeTruthy();

    fireEvent.click(within(tour).getByRole('button', { name: 'Weiter' }));
    expect(within(tour).getByText('Alles in einem Studio vereint')).toBeTruthy();
    expect(within(tour).getByText('Datensätze & Konflikte')).toBeTruthy();

    fireEvent.click(within(tour).getByRole('button', { name: 'Weiter' }));
    expect(within(tour).getByText('Bereit für KI & OpenCode MCP')).toBeTruthy();
  });

  it('automatically advances to Step 2 after picking a modding folder on Step 1', async () => {
    const browseFolder = vi.fn(async () => 'D:\\Steam\\steamapps\\common\\Fallout 4');
    const saveSettings = vi.fn(async () => 'Settings saved.');
    const loadEnvironment = vi.fn(async () => {});
    vi.stubGlobal('chrome', {
      webview: {
        addEventListener: vi.fn(),
        removeEventListener: vi.fn(),
        hostObjects: {
          appInterop: {
            GetPlugins: vi.fn(async () => '[]'),
            GetMo2Status: vi.fn(async () => JSON.stringify({})),
            LoadDataFolder: loadEnvironment,
          },
          backend: {
            GetRecordTypeIndex: vi.fn(async () => '[]'),
            GetLoadOrderSummary: vi.fn(async () => JSON.stringify({ TotalRecords: 120, PluginCount: 1, Plugins: ['Fallout4.esm'] })),
          },
          settings: {
            GetSettings: vi.fn(async () => JSON.stringify({})),
            SaveSettings: saveSettings,
            BrowseFolder: browseFolder,
          },
        },
      },
    });

    render(<DialogProvider><MainShell /></DialogProvider>);
    const tour = await screen.findByRole('dialog', { name: 'FO4IDE guided walkthrough' });
    expect(within(tour).getByText(`Step 1 of ${TOUR_STEPS.length}`)).toBeTruthy();

    fireEvent.click(within(tour).getByRole('button', { name: 'Pick Game / Data Folder...' }));
    await waitFor(() => expect(loadEnvironment).toHaveBeenCalledTimes(1));

    await waitFor(() => {
      expect(within(tour).getByText(`Step 2 of ${TOUR_STEPS.length}`)).toBeTruthy();
    });
  });

  it('stays on Step 1 and shows a dismissible error inside the wizard when game loading fails', async () => {
    const browseFolder = vi.fn(async () => 'D:\\Broken\\Fallout 4');
    const saveSettings = vi.fn(async () => 'Settings saved.');
    const loadEnvironment = vi.fn(async () => {
      throw new Error('Fallout4.esm not found in Data folder');
    });
    vi.stubGlobal('chrome', {
      webview: {
        addEventListener: vi.fn(),
        removeEventListener: vi.fn(),
        hostObjects: {
          appInterop: {
            GetPlugins: vi.fn(async () => '[]'),
            GetMo2Status: vi.fn(async () => JSON.stringify({})),
            LoadDataFolder: loadEnvironment,
          },
          backend: {
            GetRecordTypeIndex: vi.fn(async () => '[]'),
            GetLoadOrderSummary: vi.fn(async () => JSON.stringify({ TotalRecords: 0, PluginCount: 0, Plugins: [] })),
          },
          settings: {
            GetSettings: vi.fn(async () => JSON.stringify({})),
            SaveSettings: saveSettings,
            BrowseFolder: browseFolder,
          },
        },
      },
    });

    render(<DialogProvider><MainShell /></DialogProvider>);
    const tour = await screen.findByRole('dialog', { name: 'FO4IDE guided walkthrough' });

    fireEvent.click(within(tour).getByRole('button', { name: 'Pick Game / Data Folder...' }));
    await waitFor(() => expect(loadEnvironment).toHaveBeenCalledTimes(1));

    const alert = await within(tour).findByRole('alert');
    expect(alert.textContent).toContain('Fallout4.esm not found in Data folder');
    expect(within(tour).getByText(`Step 1 of ${TOUR_STEPS.length}`)).toBeTruthy();

    fireEvent.click(within(alert).getByRole('button', { name: 'Dismiss error' }));
    expect(within(tour).queryByRole('alert')).toBeNull();
  });

  it('stays on Step 1 when folder selection is cancelled', async () => {
    const browseFolder = vi.fn(async () => '');
    const loadEnvironment = vi.fn(async () => {});
    vi.stubGlobal('chrome', {
      webview: {
        addEventListener: vi.fn(),
        removeEventListener: vi.fn(),
        hostObjects: {
          appInterop: {
            GetPlugins: vi.fn(async () => '[]'),
            GetMo2Status: vi.fn(async () => JSON.stringify({})),
            LoadDataFolder: loadEnvironment,
          },
          backend: {
            GetRecordTypeIndex: vi.fn(async () => '[]'),
            GetLoadOrderSummary: vi.fn(async () => JSON.stringify({ TotalRecords: 0, PluginCount: 0, Plugins: [] })),
          },
          settings: {
            GetSettings: vi.fn(async () => JSON.stringify({})),
            SaveSettings: vi.fn(async () => 'Settings saved.'),
            BrowseFolder: browseFolder,
          },
        },
      },
    });

    render(<DialogProvider><MainShell /></DialogProvider>);
    const tour = await screen.findByRole('dialog', { name: 'FO4IDE guided walkthrough' });

    fireEvent.click(within(tour).getByRole('button', { name: 'Pick Game / Data Folder...' }));
    await waitFor(() => expect(browseFolder).toHaveBeenCalledTimes(1));

    expect(loadEnvironment).not.toHaveBeenCalled();
    expect(within(tour).getByText(`Step 1 of ${TOUR_STEPS.length}`)).toBeTruthy();
  });
});
