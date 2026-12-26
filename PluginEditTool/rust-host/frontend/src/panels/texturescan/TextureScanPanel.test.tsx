import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { ArchiveHost } from '../../core/backend';
import TextureScanPanel from './TextureScanPanel';

const scanResult = JSON.stringify({
  texturesScanned: 40,
  archivesScanned: 2,
  errors: 1,
  warnings: 2,
  infos: 0,
  truncated: false,
  findings: [
    { code: 'DDS_DATA_TRUNCATED', severity: 'error', archive: '', path: 'C:\\Data\\Textures\\Loose.dds', message: 'file is short' },
    { code: 'DDS_NO_MIPMAPS', severity: 'warning', archive: 'C:\\Data\\Mod - Textures.ba2', path: 'Textures\\Armor\\Iron_d.dds', message: 'no mips' },
    { code: 'DDS_NORMAL_MAP_FORMAT', severity: 'warning', archive: '', path: 'C:\\Data\\Textures\\Rock_n.dds', message: 'normal map format' },
  ],
});

function installHost(overrides: Partial<ArchiveHost> = {}) {
  const ScanTextures = vi.fn(async () => scanResult);
  const host = {
    BrowseForFile: vi.fn(async () => 'C:\\Data\\Mod.esp'),
    BrowseForFolder: vi.fn(async () => 'C:\\Data'),
    ScanTextures,
    ...overrides,
  } as unknown as ArchiveHost;
  Object.assign(window, { chrome: { webview: { hostObjects: { archive: host } } } });
  return host;
}

afterEach(() => {
  cleanup();
  localStorage.clear();
  Reflect.deleteProperty(window, 'chrome');
});

const run = () => fireEvent.click(screen.getByText('Run scan'));

describe('TextureScanPanel', () => {
  // Must catch: a scan button that fires with no scope or sends the wrong argument order to the host.
  it('runs only with a folder or plugin and passes folder, plugin and threshold to the host', async () => {
    const host = installHost();
    render(<TextureScanPanel onClose={() => {}} />);
    expect((screen.getByText('Run scan') as HTMLButtonElement).disabled).toBe(true);

    fireEvent.change(screen.getByLabelText('Folder to scan'), { target: { value: 'C:\\Data' } });
    fireEvent.change(screen.getByLabelText('Large texture threshold'), { target: { value: '2048' } });
    run();
    await screen.findByText(/40 textures in 2 archives/);
    expect(host.ScanTextures).toHaveBeenCalledWith('C:\\Data', '', '', 5000, 2048);
  });

  // Must catch: severity and code filters that hide rows permanently or ignore each other.
  it('filters findings by severity and by code', async () => {
    installHost();
    localStorage.setItem('texturescan.folder', 'C:\\Data');
    render(<TextureScanPanel onClose={() => {}} />);
    run();
    await screen.findByText('Loose.dds', { exact: false });
    expect(screen.getAllByRole('row')).toHaveLength(4);

    fireEvent.change(screen.getByLabelText('Severity filter'), { target: { value: 'error' } });
    expect(screen.getAllByRole('row')).toHaveLength(2);
    expect(screen.getByText('DDS_DATA_TRUNCATED', { selector: 'td' })).toBeTruthy();

    fireEvent.change(screen.getByLabelText('Severity filter'), { target: { value: 'warning' } });
    fireEvent.change(screen.getByLabelText('Code filter'), { target: { value: 'DDS_NO_MIPMAPS' } });
    expect(screen.getAllByRole('row')).toHaveLength(2);
    expect(screen.queryByText('DDS_NORMAL_MAP_FORMAT', { selector: 'td' })).toBeNull();
  });

  // Must catch: the Archive panel hand-off: only BA2 rows offer it, and it must carry the archive and a file-name filter.
  it('opens a BA2 finding in the Archive panel with the archive and the texture name', async () => {
    installHost();
    localStorage.setItem('texturescan.folder', 'C:\\Data');
    const onOpenArchive = vi.fn();
    render(<TextureScanPanel onClose={() => {}} onOpenArchive={onOpenArchive} />);
    run();
    await screen.findByText('Iron_d.dds', { exact: false });
    const buttons = screen.getAllByText('Open in Archives');
    expect(buttons).toHaveLength(1);
    fireEvent.click(buttons[0]);
    expect(onOpenArchive).toHaveBeenCalledWith('C:\\Data\\Mod - Textures.ba2', 'Iron_d.dds');
  });

  // Must catch: a failed scan that leaves stale results on screen or swallows the host error.
  it('shows the host error and drops the previous results', async () => {
    const ScanTextures = vi.fn()
      .mockResolvedValueOnce(scanResult)
      .mockResolvedValueOnce(JSON.stringify({ error: 'Error: path does not exist: C:\\Gone' }));
    installHost({ ScanTextures });
    localStorage.setItem('texturescan.folder', 'C:\\Data');
    render(<TextureScanPanel onClose={() => {}} />);
    run();
    await screen.findByText(/40 textures/);
    run();
    await waitFor(() => expect(screen.getByText(/path does not exist/)).toBeTruthy());
    expect(screen.queryByText(/40 textures/)).toBeNull();
  });

  // Must catch: the panel offering a scan when the desktop host predates the RPC.
  it('warns and keeps the scan disabled without the bridge method', () => {
    installHost({ ScanTextures: undefined });
    localStorage.setItem('texturescan.folder', 'C:\\Data');
    render(<TextureScanPanel onClose={() => {}} />);
    expect(screen.getByText(/bridge not available/)).toBeTruthy();
    expect((screen.getByText('Run scan') as HTMLButtonElement).disabled).toBe(true);
  });

  it('says the scan is not ported when the Rust host omits it', () => {
    const host = window as unknown as { __FO4IDE_HTTP_BRIDGE__?: boolean };
    installHost({ ScanTextures: undefined });
    host.__FO4IDE_HTTP_BRIDGE__ = true;
    try {
      render(<TextureScanPanel onClose={() => {}} />);
      expect(screen.getByText('Texture scan is not available in this host yet.')).toBeTruthy();
    } finally {
      delete host.__FO4IDE_HTTP_BRIDGE__;
    }
  });
});
