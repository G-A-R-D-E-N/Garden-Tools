import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import ModManagerPanel from './ModManagerPanel';

vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ confirm: vi.fn(async () => true) }) }));

const state = {
  instanceDir: 'C:/inst', gamePath: 'C:/game', dataDir: 'C:/game/Data', modsDir: 'C:/inst/mods',
  overwriteDir: 'C:/inst/overwrite', profile: 'Default', selectedProfile: 'Default', profiles: ['Default'],
  mods: [
    { name: 'Top', enabled: true, unmanaged: false, separator: false },
    { name: 'Bottom', enabled: false, unmanaged: false, separator: false },
  ],
  plugins: [{ name: 'Top.esp', enabled: true }],
  deployedProfile: null,
};

function stub() {
  const mods = {
    ReadInstance: vi.fn(async () => state),
    SetModEnabled: vi.fn(async () => ({})),
    Deploy: vi.fn(async () => ({ linked: 1, copied: 0, replaced: 0, warnings: ['loose files were deployed'] })),
    ScanMassPack: vi.fn(async () => ({
      mods: [
        { mod: 'Top', root: 'C:/inst/mods/Top', stem: 'Top', general: ['meshes/a.nif'],
          textures: ['textures/a.dds'], skipReason: '' },
        { mod: 'Bottom', root: 'C:/inst/mods/Bottom', stem: '', general: [], textures: [],
          skipReason: 'no plugin to name the archives after' },
      ],
    })),
    SetAside: vi.fn(async () => ({ moved: 2 })),
    CkStatus: vi.fn(async () => ({ job: null, running: false })),
  };
  const archive = { Pack: vi.fn(async () => '{}') };
  vi.stubGlobal('chrome', { webview: { hostObjects: { mods, archive } } });
  return { mods, archive };
}

async function openInstance() {
  render(<ModManagerPanel onClose={() => {}} />);
  fireEvent.change(screen.getByLabelText('Instance folder'), { target: { value: 'C:/inst' } });
  fireEvent.click(screen.getByRole('button', { name: 'Open' }));
  await screen.findByLabelText('Raise Bottom');
}

describe('ModManagerPanel', () => {
  beforeEach(() => localStorage.clear());
  afterEach(() => {
    cleanup();
    vi.unstubAllGlobals();
  });

  // Detects: a toggle sent for the wrong profile or mod, or a list that is not re-read after the change.
  it('toggles a mod in the open profile and reloads it', async () => {
    const { mods } = stub();
    await openInstance();
    fireEvent.click(screen.getByLabelText('Bottom'));
    await waitFor(() => expect(mods.ReadInstance).toHaveBeenCalledTimes(2));
    expect(mods.SetModEnabled).toHaveBeenCalledWith('C:/inst', 'Default', 'Bottom', true);
  });

  // Detects: a deploy whose warnings, such as archive invalidation, never reach the screen.
  it('shows the deploy report and its warnings', async () => {
    const { mods } = stub();
    await openInstance();
    fireEvent.click(screen.getByRole('button', { name: 'Deploy Default' }));
    expect(await screen.findByText('loose files were deployed')).toBeTruthy();
    expect(mods.Deploy).toHaveBeenCalledWith('C:/inst', 'Default', false);
  });

  // Detects: loose files moved away although packing that mod failed, which would lose them from the game.
  it('keeps the loose files of a mod whose pack failed', async () => {
    const { mods, archive } = stub();
    archive.Pack.mockRejectedValueOnce(new Error('disk full'));
    await openInstance();
    fireEvent.click(screen.getByLabelText('Move packed loose files to loose-backup'));
    fireEvent.click(screen.getByRole('button', { name: 'Scan mods' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Pack 1 mods' }));
    expect(await screen.findByText('Top: disk full')).toBeTruthy();
    expect(mods.SetAside).not.toHaveBeenCalled();
  });
});
