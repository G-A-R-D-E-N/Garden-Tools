import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import ItemSorterPanel from './ItemSorterPanel';
import { normalizePatchName, parsePreview } from './itemSorterModel';

const report = JSON.stringify({
  patch: 'ItemSorter.esp',
  style: 'bracket',
  counts: { planned: 2, already_tagged: 1, innr_instance: 1 },
  truncated: false,
  rows: [
    { key: '000800:Fallout4.esm', type: 'WEAP', editorId: 'Pistol10mm', oldName: '10mm Pistol', newName: '[Pistol] 10mm Pistol', rule: 'pistol', status: 'planned', reason: '' },
    { key: '000801:Fallout4.esm', type: 'MISC', editorId: 'Wrench', oldName: 'Wrench', newName: '[Junk] Wrench', rule: 'junk', status: 'planned', reason: '' },
    { key: '000802:Fallout4.esm', type: 'ARMO', editorId: 'ArmorLeather', oldName: 'Leather Armor', newName: '', rule: '', status: 'innr_instance', reason: 'named by an instance naming rule' },
  ],
});

function installBackend(buildResult = 'Sorter patch ItemSorter.esp: tagged 1 item(s), ESL-flagged. Ensure ItemSorter.esp loads last. SavePlugin to persist.') {
  const backend = {
    GetActivePlugins: vi.fn(async () => JSON.stringify([{ Name: 'Fallout4.esm' }, { Name: 'Mod.esp' }])),
    BuildSorterPatch: vi.fn(async (_patch: string, _style: string, _plugins: string, _excluded: string, _rules: string, _lang: string, dryRun: boolean) =>
      dryRun ? report : buildResult),
    SavePlugin: vi.fn(async () => 'Saved ItemSorter.esp'),
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { backend } } } });
  return backend;
}

afterEach(() => { cleanup(); Reflect.deleteProperty(window, 'chrome'); });

describe('itemSorterModel', () => {
  it('appends .esp only when the name has no plugin extension', () => {
    expect(normalizePatchName(' Sorted ')).toBe('Sorted.esp');
    expect(normalizePatchName('Sorted.ESL')).toBe('Sorted.ESL');
    expect(normalizePatchName('  ')).toBe('');
  });

  it('keeps the planned and reported rows from a dry-run report', () => {
    const preview = parsePreview(report);
    expect(preview.rows).toHaveLength(3);
    expect(preview.counts.already_tagged).toBe(1);
  });
});

describe('ItemSorterPanel', () => {
  it('previews as a dry run, lists planned rows and reports instance-named items apart', async () => {
    const backend = installBackend();
    render(<ItemSorterPanel onClose={() => undefined} />);
    fireEvent.click(screen.getByRole('button', { name: /Preview/ }));
    expect(await screen.findByText('[Pistol] 10mm Pistol')).toBeTruthy();
    expect(backend.BuildSorterPatch).toHaveBeenCalledWith('ItemSorter.esp', 'bracket', '', '', '', 'en', true);
    expect(screen.getByText(/2 to tag, 1 already tagged, 1 instance-named/)).toBeTruthy();
    expect(screen.getByLabelText('Reported items').textContent).toContain('ArmorLeather');
    expect(screen.queryByLabelText('Tag ArmorLeather')).toBeNull();
  });

  it('builds with the unchecked rows excluded, then saves the new patch', async () => {
    const backend = installBackend();
    render(<ItemSorterPanel onClose={() => undefined} />);
    fireEvent.click(screen.getByRole('button', { name: /Preview/ }));
    fireEvent.click(await screen.findByLabelText('Tag Wrench'));
    fireEvent.click(screen.getByRole('button', { name: /Build patch \(1\)/ }));
    await waitFor(() => expect(backend.SavePlugin).toHaveBeenCalledWith('ItemSorter.esp', ''));
    expect(backend.BuildSorterPatch).toHaveBeenLastCalledWith('ItemSorter.esp', 'bracket', '', '000801:Fallout4.esm', '', 'en', false);
    expect(await screen.findByRole('status')).toBeTruthy();
    expect(screen.getByRole('status').textContent).toContain('Sorter patch ItemSorter.esp');
    expect(screen.getByRole('status').textContent).toContain('Saved ItemSorter.esp.');
  });

  it('does not save when the build tags nothing', async () => {
    const backend = installBackend('Nothing to tag: no item name needs a tag with these rules and scope.');
    render(<ItemSorterPanel onClose={() => undefined} />);
    fireEvent.click(screen.getByRole('button', { name: /Preview/ }));
    await screen.findByText('[Junk] Wrench');
    fireEvent.click(screen.getByRole('button', { name: /Build patch/ }));
    expect((await screen.findByRole('status')).textContent).toContain('Nothing to tag');
    expect(backend.SavePlugin).not.toHaveBeenCalled();
  });

  it('drops the preview when the style changes so a stale list cannot be built', async () => {
    const backend = installBackend();
    render(<ItemSorterPanel onClose={() => undefined} />);
    fireEvent.click(screen.getByRole('button', { name: /Preview/ }));
    await screen.findByText('[Pistol] 10mm Pistol');
    fireEvent.change(screen.getByLabelText('Tag style'), { target: { value: 'icon_braces' } });
    expect(screen.queryByText('[Pistol] 10mm Pistol')).toBeNull();
    expect((screen.getByRole('button', { name: /Build patch/ }) as HTMLButtonElement).disabled).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: /Preview/ }));
    await waitFor(() => expect(backend.BuildSorterPatch).toHaveBeenLastCalledWith('ItemSorter.esp', 'icon_braces', '', '', '', 'en', true));
  });

  it('sends the chosen plugin scope and a patch name without extension as .esp', async () => {
    const backend = installBackend();
    render(<ItemSorterPanel onClose={() => undefined} />);
    const scope = screen.getByLabelText('Plugins') as HTMLSelectElement;
    await waitFor(() => expect(scope.options.length).toBe(2));
    Array.from(scope.options).forEach(o => { o.selected = o.value === 'Mod.esp'; });
    fireEvent.change(scope);
    fireEvent.change(screen.getByLabelText('Patch plugin'), { target: { value: 'MySort' } });
    fireEvent.click(screen.getByRole('button', { name: /Preview/ }));
    await waitFor(() => expect(backend.BuildSorterPatch).toHaveBeenCalledWith('MySort.esp', 'bracket', 'Mod.esp', '', '', 'en', true));
  });

  it('shows the backend error when the preview fails', async () => {
    const backend = installBackend();
    backend.BuildSorterPatch.mockRejectedValueOnce(new Error('SorterPatchFailed: boom'));
    render(<ItemSorterPanel onClose={() => undefined} />);
    fireEvent.click(screen.getByRole('button', { name: /Preview/ }));
    expect(await screen.findByText(/Preview failed: .*SorterPatchFailed: boom/)).toBeTruthy();
  });
});
