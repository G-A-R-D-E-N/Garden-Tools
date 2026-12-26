import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import AssetPipelinePanel from './AssetPipelinePanel';

const bridge = vi.hoisted(() => ({
  enabled: true,
  collect: vi.fn<(...args: unknown[]) => Promise<unknown>>(),
  optimize: vi.fn<(...args: unknown[]) => Promise<unknown>>(),
  browse: vi.fn<(...args: unknown[]) => Promise<string>>(),
}));

vi.mock('../../core/backend', () => ({
  getAssetPipeline: () => (bridge.enabled ? { CollectPlugin: bridge.collect, OptimizeFolder: bridge.optimize } : undefined),
  getArchive: () => ({ BrowseForFolder: bridge.browse }),
}));

const collectReport = {
  plugin: 'Mod.esp',
  nativeRecords: 3,
  referenced: 4,
  total: 5,
  discovered: 1,
  scripts: 2,
  voiceFiles: 3,
  packable: 2,
  loose: 3,
  archive: 0,
  missing: 1,
  unpackable: 0,
  unusable: 0,
  outsidePluginFolder: 1,
  truncated: false,
  missingAssets: [{ path: 'sound/fx/gone.xwm', records: ['000801:Mod.esp'], recordCount: 1, discovered: false }],
  unpackableAssets: [],
  unusablePaths: [],
  outsideAssets: [{ path: 'sound/fx/theirs.xwm', source: 'Other/sound/fx/theirs.xwm' }],
  warnings: [],
  skippedArchives: 0,
  modName: 'Mod',
  mainArchive: { name: 'Mod - Main.ba2', entries: 1 },
  textureArchive: { name: 'Mod - Textures.ba2', entries: 1 },
  applied: false,
};

beforeEach(() => {
  vi.resetAllMocks();
  bridge.enabled = true;
});

afterEach(cleanup);

describe('asset pipeline panel', () => {
  it('runs a dry run first and only then allows packing into the chosen folder', async () => {
    bridge.collect.mockResolvedValueOnce(collectReport).mockResolvedValueOnce({ ...collectReport, applied: true, exported: true });
    render(<AssetPipelinePanel onClose={() => {}} />);
    fireEvent.change(screen.getByLabelText('Plugin'), { target: { value: 'Mod.esp' } });
    fireEvent.change(screen.getByLabelText('Output folder'), { target: { value: 'D:/out' } });
    expect((screen.getByRole('button', { name: 'Pack' }) as HTMLButtonElement).disabled).toBe(true);

    fireEvent.click(screen.getByRole('button', { name: 'Dry run' }));
    expect(await screen.findByText('sound/fx/gone.xwm', { exact: false })).toBeTruthy();
    expect(screen.getByText('sound/fx/theirs.xwm')).toBeTruthy();
    expect(screen.getByText(/2 script\(s\), 3 voice file\(s\)/)).toBeTruthy();
    expect(bridge.collect).toHaveBeenCalledWith('Mod.esp', 'D:/out', '', false, false, 200);

    fireEvent.click(screen.getByRole('button', { name: 'Pack' }));
    await waitFor(() => expect(bridge.collect).toHaveBeenCalledTimes(2));
    expect(bridge.collect).toHaveBeenLastCalledWith('Mod.esp', 'D:/out', '', true, false, 200);
  });

  it('needs a new dry run after an input changes, so Pack never uses a stale report', async () => {
    bridge.collect.mockResolvedValueOnce(collectReport);
    render(<AssetPipelinePanel onClose={() => {}} />);
    fireEvent.change(screen.getByLabelText('Plugin'), { target: { value: 'Mod.esp' } });
    fireEvent.change(screen.getByLabelText('Output folder'), { target: { value: 'D:/out' } });
    fireEvent.click(screen.getByRole('button', { name: 'Dry run' }));
    await screen.findByText('sound/fx/gone.xwm', { exact: false });
    expect((screen.getByRole('button', { name: 'Pack' }) as HTMLButtonElement).disabled).toBe(false);

    fireEvent.change(screen.getByLabelText('Plugin'), { target: { value: 'Other.esp' } });
    expect((screen.getByRole('button', { name: 'Pack' }) as HTMLButtonElement).disabled).toBe(true);
  });

  it('drops a dry run that finishes after an input changed, so Pack stays locked', async () => {
    let finish: (report: unknown) => void = () => {};
    bridge.collect.mockReturnValueOnce(new Promise(resolve => { finish = resolve; }));
    render(<AssetPipelinePanel onClose={() => {}} />);
    fireEvent.change(screen.getByLabelText('Plugin'), { target: { value: 'Mod.esp' } });
    fireEvent.change(screen.getByLabelText('Output folder'), { target: { value: 'D:/out' } });
    fireEvent.click(screen.getByRole('button', { name: 'Dry run' }));
    fireEvent.change(screen.getByLabelText('Plugin'), { target: { value: 'Other.esp' } });
    finish(collectReport);

    await waitFor(() => expect((screen.getByRole('button', { name: 'Dry run' }) as HTMLButtonElement).disabled).toBe(false));
    expect(screen.queryByText('sound/fx/gone.xwm', { exact: false })).toBeNull();
    expect((screen.getByRole('button', { name: 'Pack' }) as HTMLButtonElement).disabled).toBe(true);
  });

  it('keeps a Pack result and its error when an input changes while it runs', async () => {
    let fail: (error: Error) => void = () => {};
    bridge.collect.mockResolvedValueOnce(collectReport).mockReturnValueOnce(new Promise((_, reject) => { fail = reject; }));
    render(<AssetPipelinePanel onClose={() => {}} />);
    fireEvent.change(screen.getByLabelText('Plugin'), { target: { value: 'Mod.esp' } });
    fireEvent.change(screen.getByLabelText('Output folder'), { target: { value: 'D:/out' } });
    fireEvent.click(screen.getByRole('button', { name: 'Dry run' }));
    await screen.findByText('sound/fx/gone.xwm', { exact: false });
    fireEvent.click(screen.getByRole('button', { name: 'Pack' }));
    fireEvent.change(screen.getByLabelText('Archive name'), { target: { value: 'Renamed' } });
    fail(new Error('disk full'));

    expect(await screen.findByText(/Apply failed: .*disk full/)).toBeTruthy();
    expect((screen.getByRole('button', { name: 'Pack' }) as HTMLButtonElement).disabled).toBe(true);
  });

  it('shows the optimizer rows and passes the kind switches', async () => {
    bridge.optimize.mockResolvedValue({
      input: 'in', output: 'out', applied: false, nifFiles: 0, ddsFiles: 1, changed: 1, written: 0, unchanged: 0,
      fixed: 0, generatedMips: 1, converted: 0, needsMips: 0, failed: 0, truncated: false,
      items: [{ path: 'textures/flat.dds', kind: 'dds', action: 'generated_mips', detail: '1 -> 3 mips', checks: [], written: false }],
    });
    render(<AssetPipelinePanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: 'Optimize folder' }));
    fireEvent.change(screen.getByLabelText('Input folder'), { target: { value: 'D:/in' } });
    fireEvent.change(screen.getByLabelText('Output folder'), { target: { value: 'D:/out' } });
    fireEvent.click(screen.getByLabelText('NIF lint and repair'));

    fireEvent.click(screen.getByRole('button', { name: 'Dry run' }));
    expect(await screen.findByText(/textures\/flat\.dds: generated_mips \(1 -> 3 mips\)/)).toBeTruthy();
    expect(bridge.optimize).toHaveBeenCalledWith('D:/in', 'D:/out', false, true, false, 200, false);

    fireEvent.click(screen.getByLabelText('Compress uncompressed textures'));
    fireEvent.click(screen.getByRole('button', { name: 'Dry run' }));
    await waitFor(() => expect(bridge.optimize).toHaveBeenLastCalledWith('D:/in', 'D:/out', false, true, false, 200, true));
  });

  it('reports a refused run and stays unavailable without the bridge', async () => {
    bridge.collect.mockRejectedValue(new Error('Refusing to overwrite existing file'));
    render(<AssetPipelinePanel onClose={() => {}} />);
    fireEvent.change(screen.getByLabelText('Plugin'), { target: { value: 'Mod.esp' } });
    fireEvent.click(screen.getByRole('button', { name: 'Dry run' }));
    expect(await screen.findByText(/Dry run failed: Refusing to overwrite/)).toBeTruthy();
    cleanup();

    bridge.enabled = false;
    render(<AssetPipelinePanel onClose={() => {}} />);
    expect(screen.getByText(/bridge not available/)).toBeTruthy();
    expect((screen.getByRole('button', { name: 'Dry run' }) as HTMLButtonElement).disabled).toBe(true);
  });
});
