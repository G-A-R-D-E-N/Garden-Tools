import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { ConfirmRequest } from '../../core/useDialogs';
import SpreadsheetPanel from './SpreadsheetPanel';

const dialogs = vi.hoisted(() => ({ confirm: vi.fn<(req: ConfirmRequest) => Promise<boolean>>() }));
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ confirm: dialogs.confirm }) }));

const grid = JSON.stringify({
  columns: ['Name'],
  rows: [{ formKey: '000800:Mod.esp', editorId: 'Npc', cells: ['Old'], editable: [true] }],
  total: 1,
  offset: 0,
});

function installBackend(setField: () => Promise<string>) {
  const backend = {
    GetActivePlugins: vi.fn(async () => JSON.stringify([{ Name: 'Mod.esp' }, { Name: 'Other.esp' }])),
    GetPluginRecordTypes: vi.fn(async () => JSON.stringify(['NPC_ (1)'])),
    GetRecordsGrid: vi.fn<(plugin: string, type: string, limit: number, offset: number) => Promise<string>>(async () => grid),
    SetField: vi.fn(setField),
    SavePlugin: vi.fn(async () => 'Saved Mod.esp'),
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { backend } } } });
  return backend;
}

beforeEach(() => {
  localStorage.setItem('spreadsheet.plugin', 'Mod.esp');
  localStorage.setItem('spreadsheet.type', 'NPC_');
  dialogs.confirm.mockClear();
  dialogs.confirm.mockResolvedValue(true);
});

afterEach(() => {
  cleanup();
  localStorage.clear();
  Reflect.deleteProperty(window, 'chrome');
});

describe('SpreadsheetPanel save outcome', () => {
  it('says view only and drops Save when the host marks no cell editable', async () => {
    installBackend(async () => 'Updated').GetRecordsGrid = vi.fn(async () => grid.replace('[true]', '[false]'));
    render(<SpreadsheetPanel onClose={() => {}} />);
    fireEvent.click(screen.getByText('Load'));
    await screen.findByText(/View only/);
    expect(screen.queryByText(/Save Changes/)).toBeNull();
  });

  it('blocks editing and reload during a delayed save', async () => {
    let resolveSet: (value: string) => void = () => {};
    installBackend(() => new Promise<string>(resolve => { resolveSet = resolve; }));
    render(<SpreadsheetPanel onClose={() => {}} />);
    fireEvent.click(screen.getByText('Load'));
    fireEvent.change(await screen.findByDisplayValue('Old'), { target: { value: 'New' } });
    fireEvent.click(screen.getByText('Save Changes (1)'));
    expect((screen.getByDisplayValue('New') as HTMLInputElement).disabled).toBe(true);
    expect((screen.getByText('Load').closest('button') as HTMLButtonElement).disabled).toBe(true);
    await act(async () => { resolveSet('Updated'); });
    await screen.findByText(/^Applied 1 of 1 edit/);
  });

  it('requests later pages and returns to the first page', async () => {
    const backend = installBackend(async () => 'Updated');
    backend.GetRecordsGrid = vi.fn(async (_plugin: string, _type: string, _limit: number, offset: number) => JSON.stringify({
      columns: ['Name'], rows: [{ formKey: String(offset), editorId: 'Npc', cells: [offset ? 'Later' : 'Old'] }], total: 201, offset,
    }));
    render(<SpreadsheetPanel onClose={() => {}} />);
    fireEvent.click(screen.getByText('Load'));
    await screen.findByDisplayValue('Old');
    expect(screen.getByText('Showing 1-1 of 201')).toBeTruthy();
    fireEvent.click(screen.getByText('Next page'));
    await screen.findByDisplayValue('Later');
    expect(backend.GetRecordsGrid).toHaveBeenLastCalledWith('Mod.esp', 'NPC_', 200, 200);
    expect(screen.getByText('Showing 201-201 of 201')).toBeTruthy();
    fireEvent.click(screen.getByText('Previous page'));
    await screen.findByDisplayValue('Old');
    expect(backend.GetRecordsGrid).toHaveBeenLastCalledWith('Mod.esp', 'NPC_', 200, 0);
  });

  it('reports a save as applied when the success message contains the word error', async () => {
    const backend = installBackend(async () => 'Updated Name for 000800:Mod.esp; no error found.');
    render(<SpreadsheetPanel onClose={() => {}} />);

    fireEvent.click(screen.getByText('Load'));
    await screen.findByDisplayValue('Old');
    fireEvent.change(screen.getByDisplayValue('Old'), { target: { value: 'New' } });
    fireEvent.click(screen.getByText('Save Changes (1)').closest('button')!);

    const msg = await screen.findByText(/^Applied 1 of 1 edit/);
    expect(msg.textContent).not.toContain('failed');
    expect(backend.SavePlugin).toHaveBeenCalledWith('Mod.esp', '');
  });

  it('reports a rejected SetField call as a failed edit and skips the disk save', async () => {
    const backend = installBackend(async () => {
      throw new Error('PluginReadOnly: Refusing to edit protected or game-Data plugin: Mod.esp');
    });
    render(<SpreadsheetPanel onClose={() => {}} />);

    fireEvent.click(screen.getByText('Load'));
    await screen.findByDisplayValue('Old');
    fireEvent.change(screen.getByDisplayValue('Old'), { target: { value: 'New' } });
    fireEvent.click(screen.getByText('Save Changes (1)').closest('button')!);

    const msg = await screen.findByText(/^Applied 0 of 1 edit/);
    expect(msg.textContent).toContain('1 failed: 000800:Mod.esp.Name: PluginReadOnly');
    expect(backend.SavePlugin).not.toHaveBeenCalled();
  });

  // Detects: a failed reload after Save must not discard the save outcome, including that the file was not written.
  it('keeps the save outcome when the reload after it fails', async () => {
    const backend = installBackend(async () => 'Updated');
    backend.SavePlugin = vi.fn(async () => { throw new Error('file locked'); });
    backend.GetRecordsGrid.mockResolvedValueOnce(grid).mockRejectedValue(new Error('host gone'));
    render(<SpreadsheetPanel onClose={() => {}} />);

    fireEvent.click(screen.getByText('Load'));
    fireEvent.change(await screen.findByDisplayValue('Old'), { target: { value: 'New' } });
    fireEvent.click(screen.getByText('Save Changes (1)'));

    const msg = await screen.findByText(/Could not load: host gone/);
    expect(msg.textContent).toContain('Applied 1 of 1 edit(s). NOT saved to disk: file locked');
  });
});

describe('SpreadsheetPanel plugin selection', () => {
  it('drops the loaded grid and pending edits when another plugin is selected', async () => {
    const backend = installBackend(async () => 'Updated.');
    render(<SpreadsheetPanel onClose={() => {}} />);

    fireEvent.click(screen.getByText('Load'));
    await screen.findByDisplayValue('Old');
    fireEvent.change(screen.getByDisplayValue('Old'), { target: { value: 'New' } });
    expect(screen.getByText('Save Changes (1)')).toBeTruthy();

    await screen.findByRole('option', { name: 'Other.esp' });
    fireEvent.change(screen.getAllByRole('combobox')[0], { target: { value: 'Other.esp' } });

    await waitFor(() => expect(screen.queryByDisplayValue('New')).toBeNull());
    expect(screen.queryByDisplayValue('Old')).toBeNull();
    expect(screen.getByText('Save Changes (0)').closest('button')!.disabled).toBe(true);
    expect(backend.SetField).not.toHaveBeenCalled();
  });

  it('ignores a Load that resolves after another plugin was selected', async () => {
    const backend = installBackend(async () => 'Updated.');
    let resolveLoad: (value: string) => void = () => {};
    backend.GetRecordsGrid = vi.fn(() => new Promise<string>(resolve => { resolveLoad = resolve; }));
    render(<SpreadsheetPanel onClose={() => {}} />);

    fireEvent.click(screen.getByText('Load'));
    await screen.findByRole('option', { name: 'Other.esp' });
    fireEvent.change(screen.getAllByRole('combobox')[0], { target: { value: 'Other.esp' } });

    await act(async () => { resolveLoad(grid); });

    expect(screen.queryByDisplayValue('Old')).toBeNull();
    expect(screen.getByText('Save Changes (0)').closest('button')!.disabled).toBe(true);
    expect(screen.getByText('Pick a plugin and a record type, then Load.')).toBeTruthy();
    expect((screen.getByText('Load').closest('button') as HTMLButtonElement).disabled).toBe(true);
  });

  it('skips the reload and banner when the plugin changes while Save is pending', async () => {
    let resolveSet: (value: string) => void = () => {};
    const backend = installBackend(() => new Promise<string>(resolve => { resolveSet = resolve; }));
    render(<SpreadsheetPanel onClose={() => {}} />);

    fireEvent.click(screen.getByText('Load'));
    await screen.findByDisplayValue('Old');
    fireEvent.change(screen.getByDisplayValue('Old'), { target: { value: 'New' } });
    fireEvent.click(screen.getByText('Save Changes (1)').closest('button')!);
    await screen.findByText('Saving…');

    await screen.findByRole('option', { name: 'Other.esp' });
    fireEvent.change(screen.getAllByRole('combobox')[0], { target: { value: 'Other.esp' } });

    await act(async () => { resolveSet('Updated.'); });

    expect(screen.queryByText(/^Applied/)).toBeNull();
    expect(screen.queryByDisplayValue('Old')).toBeNull();
    expect(screen.getByText('Pick a plugin and a record type, then Load.')).toBeTruthy();
    expect(backend.GetRecordsGrid).toHaveBeenCalledTimes(1);
    expect(screen.getByText('Save Changes (0)').closest('button')!.disabled).toBe(true);
  });
});

const closes: Array<[string, () => void]> = [
  ['the × button', () => fireEvent.click(document.querySelector('.papyrus-close')!)],
  ['the backdrop', () => fireEvent.click(document.querySelector('.papyrus-overlay')!)],
];
const leaves: Array<[string, () => void]> = [
  ...closes,
  ['Load', () => fireEvent.click(screen.getByText('Load'))],
  ['a plugin switch', () => fireEvent.change(screen.getAllByRole('combobox')[0], { target: { value: 'Other.esp' } })],
];

async function openWithEdit(onClose = vi.fn()) {
  const backend = installBackend(async () => 'Updated.');
  render(<SpreadsheetPanel onClose={onClose} />);
  fireEvent.click(screen.getByText('Load'));
  await screen.findByDisplayValue('Old');
  fireEvent.change(screen.getByDisplayValue('Old'), { target: { value: 'New' } });
  return { backend, onClose };
}

describe('SpreadsheetPanel unsaved cell edits (GT-089)', () => {
  it.each(leaves)('asks before %s and keeps the pending edits when cancelled', async (_name, leave) => {
    dialogs.confirm.mockResolvedValue(false);
    const { backend, onClose } = await openWithEdit();
    leave();
    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    expect(onClose).not.toHaveBeenCalled();
    expect(screen.getByDisplayValue('New')).toBeTruthy();
    expect(screen.getByText('Save Changes (1)')).toBeTruthy();
    expect(backend.GetRecordsGrid).toHaveBeenCalledTimes(1);
  });

  it.each(closes)('closes after the user confirms discarding the pending edits via %s', async (_name, leave) => {
    const { onClose } = await openWithEdit();
    leave();
    await waitFor(() => expect(onClose).toHaveBeenCalledTimes(1));
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
  });

  it('reloads the grid without the pending edits after the user confirms Load', async () => {
    const { backend } = await openWithEdit();
    fireEvent.click(screen.getByText('Load'));
    await waitFor(() => expect(backend.GetRecordsGrid).toHaveBeenCalledTimes(2));
    await screen.findByDisplayValue('Old');
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
    expect(screen.queryByDisplayValue('New')).toBeNull();
    expect(screen.getByText('Save Changes (0)').closest('button')!.disabled).toBe(true);
  });

  it('drops the pending edits after the user confirms a plugin switch', async () => {
    const { backend } = await openWithEdit();
    await screen.findByRole('option', { name: 'Other.esp' });
    fireEvent.change(screen.getAllByRole('combobox')[0], { target: { value: 'Other.esp' } });
    await waitFor(() => expect(screen.queryByDisplayValue('New')).toBeNull());
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
    expect(screen.getByText('Save Changes (0)').closest('button')!.disabled).toBe(true);
    expect(backend.SetField).not.toHaveBeenCalled();
  });

  it('closes without asking when no edits are pending', async () => {
    installBackend(async () => 'Updated.');
    const onClose = vi.fn();
    render(<SpreadsheetPanel onClose={onClose} />);
    fireEvent.click(document.querySelector('.papyrus-close')!);
    await waitFor(() => expect(onClose).toHaveBeenCalledTimes(1));
    expect(dialogs.confirm).not.toHaveBeenCalled();
  });
});

describe('SpreadsheetPanel plugin list', () => {
  it('shows a failed plugin list read', async () => {
    const backend = installBackend(async () => 'Updated.');
    backend.GetActivePlugins.mockRejectedValue(new Error('plugins offline'));
    render(<SpreadsheetPanel onClose={() => {}} />);
    await screen.findByText('Could not list plugins: plugins offline');
  });
});
