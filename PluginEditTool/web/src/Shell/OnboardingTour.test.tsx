import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { DialogProvider } from '../core/dialogs';
import MainShell from './MainShell';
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

describe('First-time setup and page-by-page walkthrough', () => {
  it('opens automatically on first launch, walks through all pages, and persists completion', async () => {
    render(<DialogProvider><MainShell /></DialogProvider>);

    const tour = await screen.findByRole('region', { name: 'FO4IDE guided walkthrough' });
    expect(within(tour).getByText(`Step 1 of ${TOUR_STEPS.length}`)).toBeTruthy();
    expect(within(tour).getByText('Welcome to FO4IDE: First-Time Setup')).toBeTruthy();

    fireEvent.click(within(tour).getByRole('button', { name: 'Choose Game / Mods Folder' }));
    expect(await screen.findByRole('dialog', { name: 'Load Fallout 4 or Mods' })).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Close' }));

    const visitedPanels: string[] = [];
    for (let i = 0; i < TOUR_STEPS.length - 1; i++) {
      fireEvent.click(within(tour).getByRole('button', { name: 'Next' }));
      if (screen.queryByTestId('panel-cell')) visitedPanels.push('cell');
      if (screen.queryByTestId('panel-nif')) visitedPanels.push('nif');
      if (screen.queryByTestId('panel-papyrus')) visitedPanels.push('papyrus');
      if (screen.queryByTestId('panel-archive')) visitedPanels.push('archive');
      if (screen.queryByTestId('panel-save-cleaner')) visitedPanels.push('save-cleaner');
    }

    expect(visitedPanels).toContain('cell');
    expect(visitedPanels).toContain('nif');
    expect(visitedPanels).toContain('papyrus');
    expect(visitedPanels).toContain('archive');
    expect(visitedPanels).toContain('save-cleaner');
    expect(within(tour).getByText(`Step ${TOUR_STEPS.length} of ${TOUR_STEPS.length}`)).toBeTruthy();

    fireEvent.click(within(tour).getByRole('button', { name: 'Back' }));
    expect(within(tour).getByText(`Step ${TOUR_STEPS.length - 1} of ${TOUR_STEPS.length}`)).toBeTruthy();
    fireEvent.click(within(tour).getByRole('button', { name: 'Next' }));

    fireEvent.click(within(tour).getByRole('button', { name: 'Finish' }));
    expect(screen.queryByRole('region', { name: 'FO4IDE guided walkthrough' })).toBeNull();
    expect(localStorage.getItem(ONBOARDING_STORAGE_KEY)).toBe('1');
  });

  it('does not auto-open after completion and can be replayed from Home or Help', async () => {
    localStorage.setItem(ONBOARDING_STORAGE_KEY, '1');
    render(<DialogProvider><MainShell /></DialogProvider>);
    expect(screen.queryByRole('region', { name: 'FO4IDE guided walkthrough' })).toBeNull();

    fireEvent.click(screen.getByRole('button', { name: 'Help' }));
    fireEvent.click(screen.getByRole('button', { name: 'Start Guided Walkthrough' }));

    const tour = await screen.findByRole('region', { name: 'FO4IDE guided walkthrough' });
    expect(within(tour).getByText(`Step 1 of ${TOUR_STEPS.length}`)).toBeTruthy();
    fireEvent.click(within(tour).getByRole('button', { name: 'Skip tour' }));
    expect(screen.queryByRole('region', { name: 'FO4IDE guided walkthrough' })).toBeNull();
  });

  it('does not dismiss the tour when pressing Escape to close an open modal', async () => {
    render(<DialogProvider><MainShell /></DialogProvider>);
    const tour = await screen.findByRole('region', { name: 'FO4IDE guided walkthrough' });

    fireEvent.click(within(tour).getByRole('button', { name: 'Choose Game / Mods Folder' }));
    expect(await screen.findByRole('dialog', { name: 'Load Fallout 4 or Mods' })).toBeTruthy();

    fireEvent.keyDown(window, { key: 'Escape' });
    expect(screen.queryByRole('dialog', { name: 'Load Fallout 4 or Mods' })).toBeNull();
    expect(screen.getByRole('region', { name: 'FO4IDE guided walkthrough' })).toBeTruthy();
    expect(localStorage.getItem(ONBOARDING_STORAGE_KEY)).toBeNull();
  });

  it('lets the user switch interface language live on Step 1 of first-time setup', async () => {
    render(<DialogProvider><MainShell /></DialogProvider>);
    const tour = await screen.findByRole('region', { name: 'FO4IDE guided walkthrough' });

    const picker = within(tour).getByRole('combobox', { name: 'Language' });
    fireEvent.change(picker, { target: { value: 'de' } });

    expect(await within(tour).findByText('Willkommen bei FO4IDE: Ersteinrichtung')).toBeTruthy();
    expect(localStorage.getItem('fo4ide.language')).toBe('de');
    expect(document.documentElement.lang).toBe('de');
  });

  it('stays on Home during Step 1 when choosing a game or MO2 folder instead of bouncing to Records', async () => {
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
    const tour = await screen.findByRole('region', { name: 'FO4IDE guided walkthrough' });
    expect(screen.getByLabelText('FO4IDE Tool Hub')).toBeTruthy();

    fireEvent.click(within(tour).getByRole('button', { name: 'Choose Game / Mods Folder' }));
    const dialog = await screen.findByRole('dialog', { name: 'Load Fallout 4 or Mods' });
    expect(tour.hasAttribute('hidden')).toBe(true);

    fireEvent.click(within(dialog).getByRole('button', { name: 'Pick Game / Data Folder...' }));
    await waitFor(() => expect(loadEnvironment).toHaveBeenCalledTimes(1));

    // Must remain on Home with Step 1 visible (not yanked to Records)
    expect(screen.getByLabelText('FO4IDE Tool Hub')).toBeTruthy();
    expect(tour.hasAttribute('hidden')).toBe(false);
    expect(within(tour).getByText(`Step 1 of ${TOUR_STEPS.length}`)).toBeTruthy();
  });
});
