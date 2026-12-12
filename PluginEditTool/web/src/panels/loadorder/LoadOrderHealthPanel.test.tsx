import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { LoadOrderHealthRow, LoadOrderHealthScan } from '../../core/backend';
import LoadOrderHealthPanel from './LoadOrderHealthPanel';

const row = (over: Partial<LoadOrderHealthRow>): LoadOrderHealthRow => ({
  Name: 'A.esp', LoadOrder: 1, Kind: 'ESP', Light: false, Writable: true, WriteNote: '',
  EslVerdict: 'eligible', EslReason: 'fits', NativeRecords: 3, OutOfRange: 0, Capacity: 2048, Pending: false,
  Error: '', Itm: 0, Udr: 0, DeletedNavmeshes: 0, DeletedRecords: 0, ...over,
});

const scanOf = (plugins: LoadOrderHealthRow[]): LoadOrderHealthScan => ({
  Plugins: plugins,
  Totals: { Plugins: plugins.length, AlreadyLight: 0, Full: plugins.length, Eligible: 1, NeedsCompaction: 0, Cannot: 0, Itm: 2, Udr: 1, DeletedNavmeshes: 0 },
});

const PLUGINS = [
  row({ Name: 'Fallout4.esm', LoadOrder: 0, Kind: 'ESM', Writable: false, WriteNote: 'Official master', Itm: null, Udr: null, DeletedNavmeshes: null, DeletedRecords: null }),
  row({ Name: 'B.esp', LoadOrder: 2, Itm: 2, Udr: 1, EslVerdict: 'needs_compaction' }),
  row({ Name: 'A.esp', LoadOrder: 1, Itm: 0, Udr: 0 }),
];

function install(overrides: Record<string, unknown> = {}) {
  const backend = {
    ScanLoadOrderHealth: vi.fn(async () => JSON.stringify(scanOf(PLUGINS))),
    FlagEslBatch: vi.fn(async () => JSON.stringify({ Results: [{ Plugin: 'A.esp', Status: 'flagged', Message: 'Flagged', Pending: true }] })),
    CleanPluginsBatch: vi.fn(async (_p: string[], _i: boolean, _u: boolean, apply: boolean) => JSON.stringify({
      Applied: apply,
      Results: [{ Plugin: 'B.esp', Status: apply ? 'applied' : 'preview', Message: apply ? 'Removed' : 'Would remove 2', Pending: apply }],
    })),
    SavePlugin: vi.fn(async (name: string) => JSON.stringify({ ok: true, plugin: name })),
    ...overrides,
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { backend } } } });
  return backend;
}

afterEach(() => {
  cleanup();
  Reflect.deleteProperty(window, 'chrome');
});

const box = (name: string) => screen.getByLabelText(`Select ${name}`) as HTMLInputElement;
const button = (text: string) => screen.getByText(text).closest('button')!;

async function loaded() {
  render(<LoadOrderHealthPanel onClose={() => {}} />);
  await screen.findByText('B.esp');
}

describe('LoadOrderHealthPanel', () => {
  it('scans on open and lists read-only plugins with a disabled checkbox', async () => {
    const backend = install();
    await loaded();
    expect(backend.ScanLoadOrderHealth).toHaveBeenCalledTimes(1);
    expect(box('Fallout4.esm').disabled).toBe(true);
    expect(screen.getByText('Read-only')).toBeTruthy();
  });

  it('shows full and light slot usage against the 254 and 4096 slot limits', async () => {
    const light = row({ Name: 'ccOfficial.esl', LoadOrder: 3, Kind: 'ESL', Light: true, Writable: false, EslVerdict: 'already_light' });
    const scan = { ...scanOf([...PLUGINS, light]), Totals: { ...scanOf(PLUGINS).Totals, Plugins: 4, Full: 3, AlreadyLight: 1 } };
    install({ ScanLoadOrderHealth: vi.fn(async () => JSON.stringify(scan)) });
    await loaded();
    const summary = document.querySelector('.loh-summary') as HTMLElement;
    expect(summary.textContent).toContain('3 / 254 full slots');
    expect(summary.textContent).toContain('1 / 4096 light slots');
  });

  it('select-all picks writable plugins only so a read-only master is never sent to a batch', async () => {
    const backend = install();
    await loaded();
    fireEvent.click(screen.getByLabelText('Select all writable plugins'));
    fireEvent.click(button('Flag selected as ESL'));
    await waitFor(() => expect(backend.FlagEslBatch).toHaveBeenCalledWith(['A.esp', 'B.esp']));
  });

  it('keeps Apply disabled until a preview of the same selection ran', async () => {
    const backend = install();
    await loaded();
    expect(button('Apply cleaning').disabled).toBe(true);
    fireEvent.click(box('B.esp'));
    expect(button('Apply cleaning').disabled).toBe(true);
    fireEvent.click(button('Clean selected (preview)'));
    await screen.findByText('Would remove 2');
    expect(backend.CleanPluginsBatch).toHaveBeenCalledWith(['B.esp'], true, true, false);
    expect(button('Apply cleaning').disabled).toBe(false);
  });

  it('drops the preview when the selection or the options change so Apply cannot run on something unseen', async () => {
    install();
    await loaded();
    fireEvent.click(box('B.esp'));
    fireEvent.click(button('Clean selected (preview)'));
    await screen.findByText('Would remove 2');
    fireEvent.click(box('A.esp'));
    expect(button('Apply cleaning').disabled).toBe(true);
    fireEvent.click(box('A.esp'));
    expect(button('Apply cleaning').disabled).toBe(false);
    fireEvent.click(screen.getByLabelText('Clean UDR'));
    expect(button('Apply cleaning').disabled).toBe(true);
  });

  it('applies the previewed cleaning, stages the plugin and saves it through SavePlugin', async () => {
    const backend = install();
    await loaded();
    fireEvent.click(box('B.esp'));
    fireEvent.click(button('Clean selected (preview)'));
    await screen.findByText('Would remove 2');
    fireEvent.click(button('Apply cleaning'));
    await waitFor(() => expect(backend.CleanPluginsBatch).toHaveBeenLastCalledWith(['B.esp'], true, true, true));
    await waitFor(() => expect(button('Save staged (1)').disabled).toBe(false));
    expect(backend.SavePlugin).not.toHaveBeenCalled();
    fireEvent.click(button('Save staged (1)'));
    await waitFor(() => expect(backend.SavePlugin).toHaveBeenCalledWith('B.esp', ''));
    await screen.findByText(/Saved 1 plugin\(s\): B\.esp/);
    expect(button('Save staged (0)').disabled).toBe(true);
  });

  it('keeps a plugin staged and shows the error when its save fails', async () => {
    install({ SavePlugin: vi.fn(async () => 'Error: disk full') });
    await loaded();
    fireEvent.click(box('A.esp'));
    fireEvent.click(button('Flag selected as ESL'));
    await waitFor(() => expect(button('Save staged (1)').disabled).toBe(false));
    fireEvent.click(button('Save staged (1)'));
    await screen.findByText(/Save failed for A\.esp: Error: disk full/);
    expect(button('Save staged (1)').disabled).toBe(false);
  });

  it('sorts by the ITM column and reverses on a second click', async () => {
    install();
    await loaded();
    const order = () => within(screen.getAllByRole('rowgroup')[1] as HTMLElement).getAllByRole('row')
      .map(r => r.querySelector('.loh-name')!.textContent);
    expect(order()).toEqual(['Fallout4.esm', 'A.esp', 'B.esp']);
    fireEvent.click(screen.getByTitle('Sort by ITM'));
    expect(order()).toEqual(['Fallout4.esm', 'A.esp', 'B.esp']);
    fireEvent.click(screen.getByTitle('Sort by ITM'));
    expect(order()).toEqual(['B.esp', 'A.esp', 'Fallout4.esm']);
  });

  it('shows a warning and does not crash when the backend bridge is missing', () => {
    render(<LoadOrderHealthPanel onClose={() => {}} />);
    expect(screen.getByText(/Backend bridge not available/)).toBeTruthy();
  });

  it('shows the error of a plugin whose scan failed instead of zero counts', async () => {
    const failed = row({ Name: 'C.esp', LoadOrder: 3, Error: 'plugin is not decodable', Itm: 0, Udr: 0 });
    install({ ScanLoadOrderHealth: vi.fn(async () => JSON.stringify(scanOf([...PLUGINS, failed]))) });
    await loaded();
    expect(screen.getByText('Scan error: plugin is not decodable')).toBeTruthy();
    const cells = within(box('C.esp').closest('tr') as HTMLElement).getAllByRole('cell').map(c => c.textContent);
    expect(cells).toContain('Error');
    expect(cells).not.toContain('0');
  });

  it('reports a scan failure instead of an empty table', async () => {
    install({ ScanLoadOrderHealth: vi.fn(async () => { throw new Error('no plugins loaded'); }) });
    render(<LoadOrderHealthPanel onClose={() => {}} />);
    await screen.findByText(/Scan failed: no plugins loaded/);
  });
});
