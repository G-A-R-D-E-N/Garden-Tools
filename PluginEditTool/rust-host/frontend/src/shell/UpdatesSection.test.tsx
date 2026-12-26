import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { DialogProvider } from '../core/dialogs';
import { holdUnsaved } from '../core/unsavedWork';
import UpdatesSection from './UpdatesSection';

const getInstalledInfo = vi.fn<() => Promise<string>>();
const checkForUpdates = vi.fn<(repo?: string) => Promise<string>>();
const downloadAndVerifyUpdate = vi.fn<(assetUrl: string, metadataUrl: string) => Promise<string>>();
const applyUpdateAndRestart = vi.fn<(stagedZipPath: string, force?: boolean) => Promise<string>>();

function stubUpdater() {
  vi.stubGlobal('chrome', {
    webview: {
      hostObjects: {
        updater: {
          GetInstalledInfo: getInstalledInfo,
          CheckForUpdates: checkForUpdates,
          DownloadAndVerifyUpdate: downloadAndVerifyUpdate,
          ApplyUpdateAndRestart: applyUpdateAndRestart,
        },
      },
    },
  });
}

beforeEach(() => {
  vi.clearAllMocks();
  getInstalledInfo.mockResolvedValue(JSON.stringify({
    currentVersion: '0.1.0-alpha.6',
    currentCommit: 'abcdef0123456789abcdef0123456789abcdef01',
    radicleAbi: '0.4',
  }));
  checkForUpdates.mockResolvedValue(JSON.stringify({
    currentVersion: '0.1.0-alpha.6',
    latestVersion: '0.1.0-alpha.7',
    updateAvailable: true,
    releaseUrl: 'https://github.com/G-A-R-D-E-N/GardenTools/releases/tag/fo4ide-v0.1.0-alpha.7',
    releaseNotes: 'Built-in auto-updater support',
    assetName: 'FO4RecordEditor-0.1.0-alpha.7.zip',
    assetUrl: 'https://github.com/G-A-R-D-E-N/GardenTools/releases/download/fo4ide-v0.1.0-alpha.7/FO4RecordEditor-0.1.0-alpha.7.zip',
    metadataUrl: 'https://github.com/G-A-R-D-E-N/GardenTools/releases/download/fo4ide-v0.1.0-alpha.7/release-metadata.txt',
    radicleAbi: '0.4',
  }));
  downloadAndVerifyUpdate.mockResolvedValue(JSON.stringify({
    stagedZipPath: 'C:\\Temp\\fo4ide-updater\\job\\FO4RecordEditor-update.zip',
    sha256: 'a'.repeat(64),
    version: '0.1.0-alpha.7',
    radicleAbi: '0.4',
  }));
  stubUpdater();
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('UpdatesSection', () => {
  it('names Garden-Tools as the default and only install source', () => {
    render(
      <UpdatesSection
        autoCheckUpdates={false}
        updateRepository=""
        onAutoCheckChange={() => {}}
        onRepositoryChange={() => {}}
      />,
    );

    expect(screen.getByPlaceholderText('G-A-R-D-E-N/Garden-Tools')).toBeTruthy();
    expect(screen.getByText(/Blank uses G-A-R-D-E-N\/Garden-Tools\. Updates install only from G-A-R-D-E-N\/Garden-Tools\./)).toBeTruthy();
  });

  it('shows installed version/ABI and fetches available release notes', async () => {
    render(
      <DialogProvider>
        <UpdatesSection
          autoCheckUpdates={true}
          updateRepository=""
          onAutoCheckChange={() => {}}
          onRepositoryChange={() => {}}
        />
      </DialogProvider>,
    );

    expect(await screen.findByText('v0.1.0-alpha.6')).toBeTruthy();
    expect(screen.getByText('0.4')).toBeTruthy();

    fireEvent.click(screen.getByRole('button', { name: /Check for Updates/i }));

    expect(await screen.findByText(/Built-in auto-updater support/)).toBeTruthy();
    expect(screen.getByRole('button', { name: /Download & Install Update/i })).toBeTruthy();
  });

  it('disables install when the host cannot download updates', async () => {
    vi.stubGlobal('chrome', { webview: { hostObjects: { updater: { CheckForUpdates: checkForUpdates } } } });
    render(
      <UpdatesSection
        autoCheckUpdates={true}
        updateRepository=""
        onAutoCheckChange={() => {}}
        onRepositoryChange={() => {}}
      />,
    );

    fireEvent.click(screen.getByRole('button', { name: /Check for Updates/i }));

    const install = await screen.findByRole('button', { name: /Download & Install Update/i });
    expect((install as HTMLButtonElement).disabled).toBe(true);
  });

  it('shows the friendly no-feed message instead of a failure prefix', async () => {
    checkForUpdates.mockRejectedValueOnce(
      new Error('No update feed is available; check the Nexus page for new versions.'));

    render(
      <DialogProvider>
        <UpdatesSection
          autoCheckUpdates={true}
          updateRepository=""
          onAutoCheckChange={() => {}}
          onRepositoryChange={() => {}}
        />
      </DialogProvider>,
    );

    fireEvent.click(await screen.findByRole('button', { name: /Check for Updates/i }));

    expect(await screen.findByText('No update feed is available; check the Nexus page for new versions.')).toBeTruthy();
    expect(screen.queryByText(/Update check failed/)).toBeNull();
  });

  it('shows the no-feed message without the bridge target.method and error-type prefix (regression: the prefixed bridge error never matched the friendly-message check and surfaced as "Update check failed: updater.Check: NoUpdateFeed: ...")', async () => {
    checkForUpdates.mockRejectedValueOnce(
      new Error('updater.Check: NoUpdateFeed: No update feed is available'));

    render(
      <DialogProvider>
        <UpdatesSection
          autoCheckUpdates={true}
          updateRepository=""
          onAutoCheckChange={() => {}}
          onRepositoryChange={() => {}}
        />
      </DialogProvider>,
    );

    fireEvent.click(await screen.findByRole('button', { name: /Check for Updates/i }));

    expect(await screen.findByText('No update feed is available')).toBeTruthy();
    expect(screen.queryByText(/Update check failed/)).toBeNull();
    expect(screen.queryByText(/NoUpdateFeed/)).toBeNull();
  });

  it('strips the bridge prefix from other failed checks too', async () => {
    checkForUpdates.mockRejectedValueOnce(
      new Error('updater.Check: NetworkError: Could not reach GitHub'));

    render(
      <DialogProvider>
        <UpdatesSection
          autoCheckUpdates={true}
          updateRepository=""
          onAutoCheckChange={() => {}}
          onRepositoryChange={() => {}}
        />
      </DialogProvider>,
    );

    fireEvent.click(await screen.findByRole('button', { name: /Check for Updates/i }));

    expect(await screen.findByText('Update check failed: Could not reach GitHub')).toBeTruthy();
  });

  it('does not restart over unsaved panel work when the prompt is cancelled', async () => {
    const release = holdUnsaved('nif', 'paint strokes');
    try {
      render(
        <DialogProvider>
          <UpdatesSection
            autoCheckUpdates={true}
            updateRepository=""
            onAutoCheckChange={() => {}}
            onRepositoryChange={() => {}}
          />
        </DialogProvider>,
      );

      fireEvent.click(await screen.findByRole('button', { name: /Check for Updates/i }));
      fireEvent.click(await screen.findByRole('button', { name: /Download & Install Update/i }));

      expect(await screen.findByText('Restarting to update discards the unsaved paint strokes.')).toBeTruthy();
      fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
      expect(await screen.findByText(/Update cancelled/i)).toBeTruthy();
      expect(applyUpdateAndRestart).not.toHaveBeenCalled();
    } finally {
      release();
    }
  });

  it('asks for confirmation before forcing restart when unsaved plugin edits exist', async () => {
    applyUpdateAndRestart.mockRejectedValueOnce(new Error('PluginHasPendingChanges: MyPatch.esp'));
    applyUpdateAndRestart.mockResolvedValueOnce(JSON.stringify({
      scheduled: true,
      unsupported: false,
      message: 'Update scheduled. FO4RecordEditor will restart shortly.',
    }));

    render(
      <DialogProvider>
        <UpdatesSection
          autoCheckUpdates={true}
          updateRepository=""
          onAutoCheckChange={() => {}}
          onRepositoryChange={() => {}}
        />
      </DialogProvider>,
    );

    fireEvent.click(await screen.findByRole('button', { name: /Check for Updates/i }));
    fireEvent.click(await screen.findByRole('button', { name: /Download & Install Update/i }));

    expect(await screen.findByText('Unsaved plugin edits')).toBeTruthy();
    expect(applyUpdateAndRestart).toHaveBeenCalledTimes(1);
    expect(applyUpdateAndRestart).toHaveBeenCalledWith(
      'C:\\Temp\\fo4ide-updater\\job\\FO4RecordEditor-update.zip',
      false,
    );

    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    await waitFor(() => {
      expect(screen.getByText(/Update cancelled/i)).toBeTruthy();
    });
    expect(applyUpdateAndRestart).toHaveBeenCalledTimes(1);
  });
});
