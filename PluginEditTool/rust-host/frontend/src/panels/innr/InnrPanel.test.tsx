import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { PluginInnrHost } from '../../core/backend';
import InnrPanel from './InnrPanel';

const DRY = 'DRY RUN: would merge 2 INNR record(s) into Patch.esp (0 held by one plugin left alone).\nRe-run with apply=true to write.';
const DONE = 'Merged 2 INNR record(s) into Patch.esp (0 held by one plugin left alone).\nSavePlugin to persist Patch.esp.';

function installHost(overrides: Partial<PluginInnrHost> = {}): PluginInnrHost {
  const host: PluginInnrHost = {
    MergeInnr: vi.fn(async (_s: string, _p: string, apply: boolean) => apply ? DONE : DRY),
    ExportInnr: vi.fn(async () => ({ records: 1, skipped: [], json: { format: 'innr', version: 1, records: [] } })),
    ImportInnr: vi.fn(async (_j: string, _p: string, apply: boolean) =>
      apply ? 'Imported 1 INNR record(s) into Patch.esp.' : 'DRY RUN: would import 1 INNR record(s) into Patch.esp.'),
    ...overrides,
  };
  Object.assign(window, {
    chrome: {
      webview: {
        hostObjects: {
          plugin: host,
          appInterop: {
            GetPlugins: vi.fn(async () => JSON.stringify([{ Key: 'A.esp' }, { Key: 'B.esp' }, { Key: 'Patch.esp' }])),
          },
        },
      },
    },
  });
  return host;
}

async function pickTwoAndPatch() {
  await screen.findByRole('checkbox', { name: 'A.esp' });
  fireEvent.click(screen.getByRole('checkbox', { name: 'A.esp' }));
  fireEvent.click(screen.getByRole('checkbox', { name: 'B.esp' }));
  fireEvent.change(screen.getByRole('combobox', { name: 'Patch plugin' }), { target: { value: 'Patch.esp' } });
}

afterEach(() => {
  cleanup();
  Reflect.deleteProperty(window, 'chrome');
});

describe('InnrPanel', () => {
  it('says the bridge is unavailable outside the desktop host (catches a silent dead card in the browser)', () => {
    render(<InnrPanel onClose={() => {}} />);
    expect(screen.getByText(/Plugin bridge not available/)).toBeTruthy();
  });

  it('keeps Preview off until two sources and a patch are chosen (catches a one-plugin merge request)', async () => {
    installHost();
    render(<InnrPanel onClose={() => {}} />);
    await screen.findByRole('checkbox', { name: 'A.esp' });
    const preview = screen.getByRole('button', { name: 'Preview merge' }) as HTMLButtonElement;
    expect(preview.disabled).toBe(true);
    fireEvent.click(screen.getByRole('checkbox', { name: 'A.esp' }));
    fireEvent.change(screen.getByRole('combobox', { name: 'Patch plugin' }), { target: { value: 'Patch.esp' } });
    expect(preview.disabled).toBe(true);
    fireEvent.click(screen.getByRole('checkbox', { name: 'B.esp' }));
    expect(preview.disabled).toBe(false);
  });

  it('previews with apply false and writes only after the preview (catches a first click that writes the patch)', async () => {
    const host = installHost();
    render(<InnrPanel onClose={() => {}} />);
    await pickTwoAndPatch();
    const apply = screen.getByRole('button', { name: 'Merge into patch' }) as HTMLButtonElement;
    expect(apply.disabled).toBe(true);

    fireEvent.click(screen.getByRole('button', { name: 'Preview merge' }));
    await screen.findByText(/DRY RUN: would merge 2 INNR/);
    expect(host.MergeInnr).toHaveBeenLastCalledWith('A.esp,B.esp', 'Patch.esp', false);
    expect(apply.disabled).toBe(false);

    fireEvent.click(apply);
    await screen.findByText(/Merged 2 INNR/);
    expect(host.MergeInnr).toHaveBeenLastCalledWith('A.esp,B.esp', 'Patch.esp', true);
    expect(apply.disabled).toBe(true);
  });

  it('drops the preview when the selection changes (catches merging a different set than the one previewed)', async () => {
    installHost();
    render(<InnrPanel onClose={() => {}} />);
    await pickTwoAndPatch();
    fireEvent.click(screen.getByRole('button', { name: 'Preview merge' }));
    await screen.findByText(/DRY RUN/);
    const apply = screen.getByRole('button', { name: 'Merge into patch' }) as HTMLButtonElement;
    expect(apply.disabled).toBe(false);
    fireEvent.click(screen.getByRole('checkbox', { name: 'B.esp' }));
    expect(apply.disabled).toBe(true);
  });

  it('refuses to apply a preview that would write nothing (catches an empty merge reported as done)', async () => {
    installHost({ MergeInnr: vi.fn(async () => 'DRY RUN: would merge 0 INNR record(s) into Patch.esp (2 held by one plugin left alone).') });
    render(<InnrPanel onClose={() => {}} />);
    await pickTwoAndPatch();
    fireEvent.click(screen.getByRole('button', { name: 'Preview merge' }));
    await screen.findByText(/would merge 0/);
    expect((screen.getByRole('button', { name: 'Merge into patch' }) as HTMLButtonElement).disabled).toBe(true);
  });

  it('shows the bridge error and keeps Merge off (catches a failed preview unlocking the write)', async () => {
    installHost({ MergeInnr: vi.fn(async () => { throw new Error('plugin.MergeInnr: PluginNotLoaded: Patch plugin is not loaded'); }) });
    render(<InnrPanel onClose={() => {}} />);
    await pickTwoAndPatch();
    fireEvent.click(screen.getByRole('button', { name: 'Preview merge' }));
    await screen.findByText(/Merge preview failed: .*PluginNotLoaded/);
    expect((screen.getByRole('button', { name: 'Merge into patch' }) as HTMLButtonElement).disabled).toBe(true);
  });

  it('exports the chosen plugins and downloads the document (catches exporting the wrong plugin list)', async () => {
    const host = installHost();
    const create = vi.fn(() => 'blob:innr');
    const revoke = vi.fn();
    Object.assign(URL, { createObjectURL: create, revokeObjectURL: revoke });
    const click = vi.spyOn(HTMLAnchorElement.prototype, 'click').mockImplementation(() => {});
    render(<InnrPanel onClose={() => {}} />);
    await screen.findByRole('checkbox', { name: 'A.esp' });
    fireEvent.click(screen.getByRole('checkbox', { name: 'A.esp' }));
    fireEvent.click(screen.getByRole('button', { name: 'Export JSON' }));
    await screen.findByText(/Exported 1 INNR record/);
    expect(host.ExportInnr).toHaveBeenCalledWith('A.esp');
    expect(click).toHaveBeenCalledTimes(1);
    expect(create).toHaveBeenCalledTimes(1);
    click.mockRestore();
  });

  it('previews and then imports a chosen JSON file into the patch (catches importing without the preview step)', async () => {
    const host = installHost();
    render(<InnrPanel onClose={() => {}} />);
    await screen.findByRole('checkbox', { name: 'A.esp' });
    fireEvent.change(screen.getByRole('combobox', { name: 'Patch plugin' }), { target: { value: 'Patch.esp' } });
    const file = new File(['{"format":"innr","version":1,"records":[]}'], 'rules.json', { type: 'application/json' });
    Object.defineProperty(file, 'text', { value: async () => '{"format":"innr","version":1,"records":[]}' });
    fireEvent.change(screen.getByLabelText('Import file'), { target: { files: [file] } });
    await screen.findByText('rules.json');

    const apply = screen.getByRole('button', { name: 'Import into patch' }) as HTMLButtonElement;
    expect(apply.disabled).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: 'Preview import' }));
    await screen.findByText(/would import 1 INNR/);
    expect(host.ImportInnr).toHaveBeenLastCalledWith('{"format":"innr","version":1,"records":[]}', 'Patch.esp', false);
    fireEvent.click(apply);
    await screen.findByText(/Imported 1 INNR/);
    expect(host.ImportInnr).toHaveBeenLastCalledWith('{"format":"innr","version":1,"records":[]}', 'Patch.esp', true);
  });
});
