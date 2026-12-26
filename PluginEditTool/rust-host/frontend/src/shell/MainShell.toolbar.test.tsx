import { useEffect, useState } from 'react';
import { act, cleanup, fireEvent, render, screen, within } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { DialogProvider } from '../core/dialogs';
import { holdUnsaved } from '../core/unsavedWork';
import MainShell from './MainShell';
import { useIsPaneActive } from './workbenchContext';

const hiddenTabShortcut = vi.hoisted(() => vi.fn());

function MockPapyrusPanel({ onClose }: { onClose: () => void }) {
  const [draft, setDraft] = useState('');
  return (
    <div data-testid="panel-papyrus">
      <input aria-label="Papyrus test draft" value={draft} onChange={e => setDraft(e.target.value)} />
      <button onClick={onClose}>Close Papyrus</button>
    </div>
  );
}

function MockBlueprintPanel({ onClose }: { onClose: () => void }) {
  const active = useIsPaneActive();
  useEffect(() => {
    if (!active) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Delete' || ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'z')) {
        hiddenTabShortcut(e.key);
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [active]);
  return <div data-testid="panel-blueprint"><button onClick={onClose}>Close Blueprint</button></div>;
}

vi.mock('../panels/papyrus/PapyrusPanel', () => ({ default: MockPapyrusPanel }));
vi.mock('../panels/swf/SwfPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-swf"><button onClick={onClose}>Close SWF</button></div> }));
vi.mock('../panels/record/DestructiblePanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-destructible"><button onClick={onClose}>Close Destructible</button></div> }));
vi.mock('../panels/nif/NifPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-nif"><button onClick={onClose}>Close NIF</button></div> }));
vi.mock('../panels/plugin/MastersPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-masters"><button onClick={onClose}>Close Masters</button></div> }));
vi.mock('../panels/archive/ArchivePanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-archive"><button onClick={onClose}>Close Archives</button></div> }));
vi.mock('../panels/record/LocalizationPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-localization"><button onClick={onClose}>Close Localization</button></div> }));
vi.mock('../panels/innr/InnrPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-innr"><button onClick={onClose}>Close Item Naming</button></div> }));
vi.mock('../panels/itemsorter/ItemSorterPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-item-sorter"><button onClick={onClose}>Close Item Sorter</button></div> }));
vi.mock('../panels/weaponfit/WeaponFitPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-weapon-fit"><button onClick={onClose}>Close Weapon Fit</button></div> }));
vi.mock('../panels/audio/AudioPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-audio"><button onClick={onClose}>Close Audio</button></div> }));
vi.mock('../panels/material/MaterialPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-materials"><button onClick={onClose}>Close Materials</button></div> }));
vi.mock('../panels/cell/CellPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-cell"><button onClick={onClose}>Close Cell</button></div> }));
vi.mock('../panels/assetpipeline/AssetPipelinePanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-asset-pipeline"><button onClick={onClose}>Close Asset Pipeline</button></div> }));
vi.mock('../panels/previs/PrevisPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-previs"><button onClick={onClose}>Close Previs</button></div> }));
vi.mock('../panels/loadorder/LoadOrderReportPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-load-order-report"><button onClick={onClose}>Close Load order report</button></div> }));
vi.mock('../panels/loadorder/LoadOrderHealthPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-load-order-health"><button onClick={onClose}>Close Load Order Health</button></div> }));
vi.mock('../panels/record/SpreadsheetPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-spreadsheet"><button onClick={onClose}>Close Spreadsheet</button></div> }));
vi.mock('../panels/applyscript/ApplyScriptPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-apply-script"><button onClick={onClose}>Close Apply Script</button></div> }));
vi.mock('../panels/patchrules/PatchRulesPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-patch-rules"><button onClick={onClose}>Close Patch Rules</button></div> }));
vi.mock('../Blueprint/BlueprintPanel', () => ({ default: MockBlueprintPanel }));
vi.mock('../panels/hkx/HkxPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-hkx"><button onClick={onClose}>Close Animation</button></div> }));
vi.mock('../panels/lod/LodPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-lod"><button onClick={onClose}>Close LODGen</button></div> }));
vi.mock('../panels/save/SaveCleanerPanel', () => ({ default: () => <div data-testid="panel-save-cleaner">Save Cleaner Panel</div> }));
vi.mock('../Editors/EditorsHome', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-editors"><button onClick={onClose}>Close Editors</button></div> }));
vi.mock('../panels/diagnostics/PapyrusLogPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-papyrus-log"><button onClick={onClose}>Close Papyrus Log</button></div> }));
vi.mock('../panels/debug/DebugToolsPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-debug-tools"><button onClick={onClose}>Close Debug Tools</button></div> }));
vi.mock('../panels/debug/DebugChecksPanel', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-debug-checks"><button onClick={onClose}>Close Debug Checks</button></div> }));
vi.mock('./SettingsModal', () => ({ default: ({ onClose }: { onClose: () => void }) => <div data-testid="panel-settings"><button onClick={onClose}>Close Settings</button></div> }));

beforeEach(() => {
  localStorage.clear();
  localStorage.setItem('fo4ide.onboarding.v1.done', '1');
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

function launchTool(label: string) {
  fireEvent.click(screen.getByRole('button', { name: 'Tools' }));
  const dialog = screen.getByRole('dialog', { name: 'FO4IDE tools launcher' });
  fireEvent.click(within(dialog).getByText(label));
}

describe('MainShell studio workbench layout', () => {
  it('removes legacy left sidebars, keeps chat collapsed by default, and renders categorized launcher', () => {
    const { container } = render(<DialogProvider><MainShell /></DialogProvider>);
    expect(container.querySelector('.shell-left')).toBeNull();
    expect(container.querySelector('.activity-bar')).toBeNull();
    expect(container.querySelector('.sidebar')).toBeNull();
    expect(container.querySelector('.sidebar-resizer')).toBeNull();
    expect(screen.queryByText('JD')).toBeNull();
    expect((container.querySelector('.shell-chat') as HTMLElement | null)?.style.display).toBe('none');
    expect(screen.getByRole('navigation', { name: 'FO4IDE workspaces' })).toBeTruthy();
  });

  it('opens tools as docked workbench tabs, preserves tab state, and closes tabs cleanly', () => {
    render(<DialogProvider><MainShell /></DialogProvider>);
    const nav = screen.getByRole('navigation', { name: 'FO4IDE workspaces' });

    fireEvent.click(within(nav).getByRole('button', { name: 'Home' }));
    expect(screen.getByRole('heading', { name: 'FO4IDE' })).toBeTruthy();
    const hub = screen.getByLabelText('FO4IDE Tool Hub');
    fireEvent.click(within(hub).getByRole('button', { name: /World & 3D/ }));
    expect(within(hub).getByText('Cell Viewer')).toBeTruthy();
    fireEvent.click(within(hub).getByRole('button', { name: 'All Tools' }));

    launchTool('Papyrus');
    const draftInput = screen.getByLabelText('Papyrus test draft') as HTMLInputElement;
    fireEvent.change(draftInput, { target: { value: 'Scriptname MyQuest' } });

    launchTool('NIF 3D');
    expect(screen.getByTestId('panel-nif')).toBeTruthy();

    fireEvent.click(within(nav).getByRole('button', { name: 'Papyrus' }));
    expect((screen.getByLabelText('Papyrus test draft') as HTMLInputElement).value).toBe('Scriptname MyQuest');

    fireEvent.click(within(nav).getByRole('button', { name: 'Close Papyrus' }));
    expect(screen.queryByTestId('panel-papyrus')).toBeNull();
  });

  it('keeps the active tab when another tab closes, and Home cannot be closed', () => {
    render(<DialogProvider><MainShell /></DialogProvider>);
    const nav = screen.getByRole('navigation', { name: 'FO4IDE workspaces' });
    launchTool('Papyrus');
    launchTool('NIF 3D');

    fireEvent.click(within(nav).getByRole('button', { name: 'Close Papyrus' }));

    expect(within(nav).getByRole('button', { name: 'NIF 3D' }).getAttribute('aria-pressed')).toBe('true');
    expect(within(nav).queryByRole('button', { name: 'Close Home' })).toBeNull();
  });

  it('disables global keyboard handlers on hidden tabs and restores them when reactivated', () => {
    hiddenTabShortcut.mockClear();
    render(<DialogProvider><MainShell /></DialogProvider>);
    const nav = screen.getByRole('navigation', { name: 'FO4IDE workspaces' });

    launchTool('Blueprint');
    fireEvent.keyDown(window, { key: 'Delete' });
    expect(hiddenTabShortcut).toHaveBeenCalledTimes(1);

    fireEvent.click(within(nav).getByRole('button', { name: 'Records' }));
    fireEvent.keyDown(window, { key: 'Delete' });
    fireEvent.keyDown(window, { key: 'z', ctrlKey: true });
    expect(hiddenTabShortcut).toHaveBeenCalledTimes(1);

    fireEvent.click(within(nav).getByRole('button', { name: 'Blueprint' }));
    fireEvent.keyDown(window, { key: 'z', ctrlKey: true });
    expect(hiddenTabShortcut).toHaveBeenCalledTimes(2);
  });

  it('launches every workspace and tool panel from the studio launcher and opens Settings', () => {
    render(<DialogProvider><MainShell /></DialogProvider>);

    const tools: Array<[string, string]> = [
      ['Save Cleaner', 'panel-save-cleaner'],
      ['Debug Tools', 'panel-debug-tools'],
      ['Cell Viewer', 'panel-cell'],
      ['NIF 3D', 'panel-nif'],
      ['SWF / AS3', 'panel-swf'],
      ['Blueprint', 'panel-blueprint'],
      ['Papyrus', 'panel-papyrus'],
      ['Archives', 'panel-archive'],
      ['Asset Pipeline', 'panel-asset-pipeline'],
      ['Audio', 'panel-audio'],
      ['Materials', 'panel-materials'],
      ['Animation', 'panel-hkx'],
      ['LODGen', 'panel-lod'],
      ['Weapon Fit', 'panel-weapon-fit'],
      ['Editors', 'panel-editors'],
      ['Apply Script', 'panel-apply-script'],
      ['Patch Rules', 'panel-patch-rules'],
      ['Localization', 'panel-localization'],
      ['Item Naming', 'panel-innr'],
      ['Item Sorter', 'panel-item-sorter'],
      ['Previs', 'panel-previs'],
      ['Load Order Health', 'panel-load-order-health'],
      ['Script Log', 'panel-papyrus-log'],
      ['Load order report', 'panel-load-order-report'],
    ];

    for (const [label, testId] of tools) {
      launchTool(label);
      expect(screen.getByTestId(testId)).toBeTruthy();
    }

    fireEvent.click(screen.getByRole('button', { name: 'Open Settings' }));
    expect(screen.getByTestId('panel-settings')).toBeTruthy();
  });

  it('asks before the tab close button drops unsaved panel work', async () => {
    const release = holdUnsaved('nif', 'paint strokes');
    try {
      render(<DialogProvider><MainShell /></DialogProvider>);
      const nav = screen.getByRole('navigation', { name: 'FO4IDE workspaces' });
      launchTool('NIF 3D');
      const close = () => fireEvent.click(within(nav).getByRole('button', { name: 'Close NIF 3D' }));

      close();
      expect(screen.getByText('Closing the tab discards the unsaved paint strokes.')).toBeTruthy();
      await act(async () => { fireEvent.click(screen.getByRole('button', { name: 'Cancel' })); });
      expect(screen.getByTestId('panel-nif')).toBeTruthy();

      close();
      await act(async () => { fireEvent.click(screen.getByRole('button', { name: 'Discard' })); });
      expect(screen.queryByTestId('panel-nif')).toBeNull();
    } finally {
      release();
    }
  });

  it('opens Bulk Table from inside the Records workspace toolbar', () => {
    render(<DialogProvider><MainShell /></DialogProvider>);

    expect(screen.queryByRole('button', { name: 'Masters & ESL' })).toBeNull();
    fireEvent.click(screen.getByRole('button', { name: 'Bulk Table' }));
    expect(screen.getByTestId('panel-spreadsheet')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Close Spreadsheet' }));
    expect(screen.queryByTestId('panel-spreadsheet')).toBeNull();
  });
});
