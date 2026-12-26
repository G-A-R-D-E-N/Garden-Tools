import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { MaterialHost } from '../../core/backend';
import type { ConfirmRequest } from '../../core/useDialogs';
import MaterialPanel from './MaterialPanel';

const dialogs = vi.hoisted(() => ({ confirm: vi.fn<(req: ConfirmRequest) => Promise<boolean>>() }));
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ confirm: dialogs.confirm }) }));
vi.mock('../../dataFiles/DataFilePicker', () => ({
  default: ({ label, onOpen }: { label?: string; onOpen: (file: { path: string; diskPath: string }) => void }) => label
    ? <button onClick={() => onOpen({ path: 'Textures/Rock_d.dds', diskPath: 'C:/Stage/Rock_d.dds' })}>{label}</button>
    : null,
}));

const inspected = JSON.stringify({
  fileName: 'Rock.bgsm', version: 20, format: 'BGSM',
  fields: [
    { name: 'AlphaTestRef', section: 'material', type: 'float', value: '0.5' },
    { name: 'DiffuseTexture', section: 'material', type: 'string', value: 'Textures\\Rock_d.dds' },
  ],
});

function installHost(overrides: Partial<MaterialHost> = {}) {
  const host: MaterialHost = {
    BrowseForFile: vi.fn(async () => ''),
    BrowseForFolder: vi.fn(async () => ''),
    BrowseForSave: vi.fn(async () => ''),
    ToJson: vi.fn(async () => 'Wrote it.'),
    FromJson: vi.fn(async () => 'Wrote it.'),
    ConvertFolder: vi.fn(async () => JSON.stringify({ wouldConvert: 0, skippedExisting: 0 })),
    UpgradePbr: vi.fn(async () => JSON.stringify({ dryRun: true, found: 0, ready: 0, upgraded: 0, skipped: 0, failed: 0, warnings: [], items: [] })),
    Inspect: vi.fn(async () => inspected),
    SetFields: vi.fn(async (_path: string, fieldsJson: string) => `Set ${Object.keys(JSON.parse(fieldsJson)).length} field(s)`),
    OpenFolder: vi.fn(async () => ''),
    StageDroppedFile: vi.fn(async (name: string) => `C:/Stage/${name}`),
    ...overrides,
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { material: host } } } });
  return host;
}

afterEach(() => {
  dialogs.confirm.mockReset();
  cleanup();
  localStorage.clear();
  Reflect.deleteProperty(window, 'chrome');
});

describe('MaterialPanel', () => {
  // Detects: a material opened on its own must load through Inspect and save through SetFields with only the edited field.
  it('browses to a material, shows its fields and saves an edit back to the same file', async () => {
    const host = installHost({ BrowseForFile: vi.fn(async () => 'D:\\Data\\Materials\\Rock.bgsm') });
    render(<MaterialPanel onClose={() => {}} />);

    fireEvent.click(screen.getByRole('button', { name: 'Browse…' }));
    await screen.findByText('AlphaTestRef');
    expect(host.Inspect).toHaveBeenCalledWith('D:\\Data\\Materials\\Rock.bgsm');
    expect(screen.getByText('Rock.bgsm (BGSM v20)')).toBeTruthy();

    fireEvent.change(screen.getByDisplayValue('0.5'), { target: { value: '0.75' } });
    fireEvent.click(screen.getByRole('button', { name: /Save/ }));
    await waitFor(() => expect(host.SetFields).toHaveBeenCalledTimes(1));
    expect(host.SetFields).toHaveBeenCalledWith('D:\\Data\\Materials\\Rock.bgsm', JSON.stringify({ AlphaTestRef: '0.75' }), '', true);
  });

  // Detects: a dropped file must be staged and loaded from the staged path, and a non-material drop must be refused.
  it('stages a dropped .bgsm and refuses other files', async () => {
    const host = installHost();
    render(<MaterialPanel onClose={() => {}} />);
    const zone = screen.getByPlaceholderText(/drag a \.bgsm/).parentElement as HTMLElement;
    const file = (name: string) => new File([new Uint8Array([1, 2, 3])], name);

    fireEvent.drop(zone, { dataTransfer: { files: [file('notes.txt')] } });
    await screen.findByText('Drop a .bgsm or .bgem file.');
    expect(host.StageDroppedFile).not.toHaveBeenCalled();

    fireEvent.drop(zone, { dataTransfer: { files: [file('Rock.bgsm')] } });
    await screen.findByText('AlphaTestRef');
    expect(host.StageDroppedFile).toHaveBeenCalledWith('Rock.bgsm', btoa('\u0001\u0002\u0003'));
    expect(host.Inspect).toHaveBeenCalledWith('C:/Stage/Rock.bgsm');
  });

  // Detects: edits to a dropped material must not be saved into the staged temp copy, which would silently leave the original unchanged.
  it('blocks saving a dropped material and points to Browse for the original', async () => {
    const host = installHost();
    render(<MaterialPanel onClose={() => {}} />);
    const zone = screen.getByPlaceholderText(/drag a \.bgsm/).parentElement as HTMLElement;
    fireEvent.drop(zone, { dataTransfer: { files: [new File([new Uint8Array([1])], 'Rock.bgsm')] } });
    await screen.findByText('AlphaTestRef');

    fireEvent.change(screen.getByDisplayValue('0.5'), { target: { value: '0.75' } });
    const save = screen.getByRole('button', { name: /Save/ }) as HTMLButtonElement;
    expect(save.disabled).toBe(true);
    fireEvent.click(save);
    expect(screen.getByText(/Temporary copy -- Browse/)).toBeTruthy();
    expect(host.SetFields).not.toHaveBeenCalled();

    vi.mocked(host.BrowseForFile).mockResolvedValue('D:\\Data\\Materials\\Rock.bgsm');
    dialogs.confirm.mockResolvedValue(true);
    fireEvent.click(screen.getByRole('button', { name: 'Browse…' }));
    await waitFor(() => expect(host.Inspect).toHaveBeenCalledWith('D:\\Data\\Materials\\Rock.bgsm'));
    await screen.findByText(/Save target:/);
    fireEvent.change(screen.getByDisplayValue('0.5'), { target: { value: '0.75' } });
    fireEvent.click(screen.getByRole('button', { name: /Save/ }));
    await waitFor(() => expect(host.SetFields).toHaveBeenCalledWith('D:\\Data\\Materials\\Rock.bgsm', JSON.stringify({ AlphaTestRef: '0.75' }), '', true));
  });

  // Detects: an Inspect failure must clear the editor and show the error instead of leaving the previous file open.
  it('shows the load error and no editor when Inspect fails', async () => {
    installHost({ Inspect: vi.fn(async () => JSON.stringify({ error: 'bad magic' })) });
    localStorage.setItem('material.path', 'D:\bad.bgsm');
    render(<MaterialPanel onClose={() => {}} />);

    fireEvent.click(screen.getByRole('button', { name: /Load Material/ }));
    await screen.findByText('Could not load material: bad magic');
    expect(screen.queryByText('AlphaTestRef')).toBeNull();
  });

  // Detects: closing with unsaved edits must ask first and keep the panel open when the user declines.
  it('asks before closing with unsaved edits', async () => {
    installHost();
    localStorage.setItem('material.path', 'D:\\Rock.bgsm');
    const onClose = vi.fn();
    render(<MaterialPanel onClose={onClose} />);
    fireEvent.click(screen.getByRole('button', { name: /Load Material/ }));
    await screen.findByText('AlphaTestRef');

    fireEvent.click(screen.getByTitle('Close'));
    await waitFor(() => expect(onClose).toHaveBeenCalledTimes(1));

    fireEvent.change(screen.getByDisplayValue('0.5'), { target: { value: '0.9' } });
    dialogs.confirm.mockResolvedValue(false);
    fireEvent.click(screen.getByTitle('Close'));
    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    expect(onClose).toHaveBeenCalledTimes(1);
  });

  // Detects: a failure while a material is open must be shown, not only in the empty state the open material replaces.
  it('shows an export failure while the material stays open', async () => {
    installHost({ BrowseForSave: vi.fn(async () => 'D:/Out/Rock.bgsm.json'), ToJson: vi.fn(async () => 'Error: disk full') });
    localStorage.setItem('material.path', 'D:/Data/Rock.bgsm');
    render(<MaterialPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Load Material/ }));
    await screen.findByText('AlphaTestRef');

    fireEvent.click(screen.getByRole('button', { name: 'Export JSON…' }));
    expect((await screen.findByRole('alert')).textContent).toBe('Export failed: disk full');
    expect(screen.getByText('AlphaTestRef')).toBeTruthy();
  });

  // Detects: a texture path must not be reported as copied when the clipboard write was refused.
  it('does not claim a texture path was copied when the clipboard refuses it', async () => {
    installHost();
    const writeText = vi.fn(async () => { throw new Error('denied'); });
    Object.defineProperty(navigator, 'clipboard', { configurable: true, value: { writeText } });
    render(<MaterialPanel onClose={() => {}} />);

    fireEvent.click(screen.getByRole('button', { name: 'Textures (DDS)…' }));
    await screen.findByText('Could not copy the texture path: Textures/Rock_d.dds');
    expect(screen.queryByText(/Copied texture path/)).toBeNull();
    Reflect.deleteProperty(navigator, 'clipboard');
  });

  // Detects: Export JSON must write the loaded material to the chosen new file and must ask before replacing an existing one.
  it('exports the loaded material to JSON and confirms before replacing an existing file', async () => {
    dialogs.confirm.mockResolvedValue(true);
    const ToJson = vi.fn(async (_path: string, _out: string, overwrite: boolean) =>
      overwrite ? 'Wrote it.' : 'Error: Output already exists, choose a new name: D:/Out/Rock.bgsm.json');
    const host = installHost({ BrowseForSave: vi.fn(async () => 'D:/Out/Rock.bgsm.json'), ToJson });
    localStorage.setItem('material.path', 'D:/Data/Rock.bgsm');
    render(<MaterialPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Load Material/ }));
    await screen.findByText('AlphaTestRef');

    fireEvent.click(screen.getByRole('button', { name: 'Export JSON…' }));
    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    await waitFor(() => expect(host.ToJson).toHaveBeenCalledTimes(2));
    expect(host.ToJson).toHaveBeenNthCalledWith(1, 'D:/Data/Rock.bgsm', 'D:/Out/Rock.bgsm.json', false);
    expect(host.ToJson).toHaveBeenNthCalledWith(2, 'D:/Data/Rock.bgsm', 'D:/Out/Rock.bgsm.json', true);
  });

  // Detects: Import JSON must build the material at the chosen output, show a refusal as an error and then load the new file.
  it('imports a JSON file into a new material and loads it', async () => {
    const host = installHost({
      BrowseForFile: vi.fn(async () => 'D:/In/Rock.bgsm.json'),
      BrowseForSave: vi.fn(async () => 'D:/Out/Rock.bgsm'),
    });
    render(<MaterialPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: 'Import JSON…' }));
    await screen.findByText('AlphaTestRef');
    expect(host.FromJson).toHaveBeenCalledWith('D:/In/Rock.bgsm.json', 'D:/Out/Rock.bgsm', false);
    expect(host.Inspect).toHaveBeenCalledWith('D:/Out/Rock.bgsm');
  });

  // Detects: a refused import must show the reason and must not try to load a file that was never written.
  it('shows an import refusal and loads nothing', async () => {
    const host = installHost({
      BrowseForFile: vi.fn(async () => 'D:/In/Bad.bgsm.json'),
      BrowseForSave: vi.fn(async () => 'D:/Out/Bad.bgsm'),
      FromJson: vi.fn(async () => 'Error: field AlphaTestRff is not part of this format'),
    });
    render(<MaterialPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: 'Import JSON…' }));
    await screen.findByText(/Import failed: field AlphaTestRff/);
    expect(host.Inspect).not.toHaveBeenCalled();
  });

  // Detects: the folder batch must run a dry run first and must write only after the user confirms the count.
  it('converts a folder only after the dry run count is confirmed', async () => {
    const ConvertFolder = vi.fn(async (_f: string, _d: string, dryRun: boolean) => JSON.stringify(
      dryRun ? { wouldConvert: 3, skippedExisting: 1 } : { converted: 3, skippedExisting: 1, failed: 0 }));
    const host = installHost({ BrowseForFolder: vi.fn(async () => 'D:/Mats'), ConvertFolder });
    dialogs.confirm.mockResolvedValueOnce(false).mockResolvedValueOnce(true);
    render(<MaterialPanel onClose={() => {}} />);

    fireEvent.click(screen.getByRole('button', { name: 'Folder to JSON…' }));
    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    expect(host.ConvertFolder).toHaveBeenCalledTimes(1);
    expect(host.ConvertFolder).toHaveBeenCalledWith('D:/Mats', 'toJson', true, false);

    fireEvent.click(screen.getByRole('button', { name: 'Folder to JSON…' }));
    await screen.findByText(/converted 3, skipped 1, failed 0/);
    expect(host.ConvertFolder).toHaveBeenLastCalledWith('D:/Mats', 'toJson', false, false);
  });

  // Detects: a PBR upgrade must write only after a dry run of the same inputs and a confirm.
  it('upgrades to PBR only after a matching dry run is confirmed', async () => {
    const UpgradePbr = vi.fn(async (_s: string, _o: string, _d: string, dryRun: boolean) => JSON.stringify({
      dryRun, found: 2, ready: dryRun ? 1 : 0, upgraded: dryRun ? 0 : 1, skipped: 1, failed: 0, warnings: [],
      items: [{ source: 'D:/Mats/a.bgsm', status: dryRun ? 'ready' : 'upgraded', detail: '', outputs: [] },
        { source: 'D:/Mats/b.bgsm', status: 'skipped', detail: 'skin and hair materials are not upgraded', outputs: [] }],
    }));
    installHost({ UpgradePbr });
    dialogs.confirm.mockResolvedValueOnce(false).mockResolvedValueOnce(true);
    render(<MaterialPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: 'Upgrade to PBR…' }));
    const type = (label: string, value: string) => fireEvent.change(screen.getByLabelText(label), { target: { value } });
    type('Source material, mesh or folder', 'D:/Mats');
    type('Output folder', 'D:/Out');
    const upgrade = screen.getByRole('button', { name: 'Upgrade' }) as HTMLButtonElement;
    expect(upgrade.disabled).toBe(true);

    fireEvent.click(screen.getByRole('button', { name: 'Dry run' }));
    await screen.findByText(/skin and hair materials are not upgraded/);
    expect(UpgradePbr).toHaveBeenLastCalledWith('D:/Mats', 'D:/Out', '', true, false);

    type('Output folder', 'D:/Other');
    expect(upgrade.disabled).toBe(true);
    type('Output folder', 'D:/Out');

    fireEvent.click(upgrade);
    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    expect(UpgradePbr).toHaveBeenCalledTimes(1);

    await waitFor(() => expect(upgrade.disabled).toBe(false));
    fireEvent.click(upgrade);
    await screen.findByText(/1 upgraded/);
    expect(UpgradePbr).toHaveBeenLastCalledWith('D:/Mats', 'D:/Out', '', false, false);
  });

  it('warns when the material bridge is missing', () => {
    render(<MaterialPanel onClose={() => {}} />);
    expect(screen.getByText(/Material bridge not available/)).toBeTruthy();
  });
});
