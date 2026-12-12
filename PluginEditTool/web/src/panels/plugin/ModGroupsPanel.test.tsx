import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { ModGroupsState, PluginHost } from '../../core/backend';
import type { ConfirmRequest } from '../../core/useDialogs';
import ModGroupsPanel from './ModGroupsPanel';
import PatchToolsPanel from './PatchToolsPanel';

const confirm = vi.hoisted(() => vi.fn<(req: ConfirmRequest) => Promise<boolean>>(async () => true));
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ confirm }) }));

const state: ModGroupsState = {
  profile: 'Default',
  hides: [{ source: 'A.esp', target: 'B.esp' }],
  text: '[Pack]\nA.esp\nB.esp\n',
  groups: [{
    name: 'Pack', enabled: true, valid: true, active: true,
    items: [
      { file: 'A.esp', crcs: [], optional: false, target: true, source: true, forbidden: false, ignoreOrder: false, ignoreOrderInBlock: false, loaded: true, currentCrc: '0000ABCD' },
      { file: 'B.esp', crcs: ['1111AAAA'], optional: false, target: true, source: true, forbidden: false, ignoreOrder: false, ignoreOrderInBlock: false, loaded: false, currentCrc: null },
    ],
  }],
};

function installHost(): PluginHost {
  const host: PluginHost = {
    GetModGroups: vi.fn(async () => state),
    SetModGroups: vi.fn(async () => state),
    ImportModGroups: vi.fn(async () => state),
    UpdateModGroupCrcs: vi.fn(async () => state),
    CreateDeltaPatch: vi.fn(async (_o: string, _n: string, _p: string, apply: boolean) => (apply ? 'Created delta patch' : 'DRY RUN: delta')),
    BatchChangeReferencingRecords: vi.fn(async () => ({
      entries: [{ line: 2, from: '000800:A.esm', to: '000800:B.esm', ok: true, result: 'DRY RUN: 1 record(s)' }],
      messages: ['Skipping line 3: bad FormID'], failed: 0, dryRun: true,
    })),
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { plugin: host } } } });
  return host;
}

afterEach(() => {
  cleanup();
  Reflect.deleteProperty(window, 'chrome');
});

describe('ModGroupsPanel', () => {
  it('lists the stored groups and sends the toggled group list back', async () => {
    const host = installHost();
    render(<ModGroupsPanel />);
    await screen.findByText('Pack');
    expect(screen.getByText('active')).toBeTruthy();
    expect(screen.getByText(/loaded 0000ABCD/)).toBeTruthy();
    fireEvent.click(screen.getByRole('checkbox'));
    await waitFor(() => expect(host.SetModGroups).toHaveBeenCalledTimes(1));
    const sent = (host.SetModGroups as ReturnType<typeof vi.fn>).mock.calls[0][0] as { name: string; enabled: boolean }[];
    expect(sent[0].name).toBe('Pack');
    expect(sent[0].enabled).toBe(false);
  });

  it('keeps edited .modgroups text when a group is toggled and blocks an empty replace', async () => {
    const host = installHost();
    render(<ModGroupsPanel />);
    await screen.findByText('Pack');
    const box = screen.getByRole('textbox') as HTMLTextAreaElement;
    fireEvent.change(box, { target: { value: '[Mine]\nC.esp\n' } });
    fireEvent.click(screen.getByRole('checkbox'));
    await waitFor(() => expect(host.SetModGroups).toHaveBeenCalledTimes(1));
    await waitFor(() => expect((screen.getByRole('checkbox') as HTMLInputElement).disabled).toBe(false));
    expect(box.value).toBe('[Mine]\nC.esp\n');
    fireEvent.change(box, { target: { value: '  ' } });
    expect((screen.getByText('Replace all groups') as HTMLButtonElement).disabled).toBe(true);
  });

  it('marks a group from a .modgroups file and offers no delete for it', async () => {
    const host = installHost();
    (host.GetModGroups as ReturnType<typeof vi.fn>).mockResolvedValue({ ...state, groups: [{ ...state.groups[0], source: 'file' }] });
    render(<ModGroupsPanel />);
    await screen.findByText('Pack');
    expect(screen.getByTitle('Read from a .modgroups file beside a loaded plugin')).toBeTruthy();
    expect(screen.queryByTitle('Delete this group')).toBeNull();
  });

  it('deletes a group and imports text with replace', async () => {
    const host = installHost();
    render(<ModGroupsPanel />);
    await screen.findByText('Pack');
    fireEvent.click(screen.getByTitle('Delete this group'));
    await waitFor(() => expect(host.SetModGroups).toHaveBeenCalledWith([]));
    confirm.mockClear();
    confirm.mockResolvedValueOnce(false);
    fireEvent.click(screen.getByText('Replace all groups'));
    await waitFor(() => expect(confirm).toHaveBeenCalledTimes(1));
    expect(host.ImportModGroups).not.toHaveBeenCalled();
    fireEvent.click(screen.getByText('Replace all groups'));
    await waitFor(() => expect(host.ImportModGroups).toHaveBeenCalledWith(state.text, true));
    fireEvent.click(screen.getByTitle('Update CRCs of this group'));
    await waitFor(() => expect(host.UpdateModGroupCrcs).toHaveBeenCalledWith('Pack', true, true));
  });

  it('shows the host error', async () => {
    const host = installHost();
    host.GetModGroups = vi.fn(async () => { throw new Error('plugin.GetModGroups: boom'); });
    render(<ModGroupsPanel />);
    await screen.findByText(/boom/);
  });
});

describe('PatchToolsPanel', () => {
  it('previews and creates a delta patch with the typed plugin names', async () => {
    const host = installHost();
    render(<PatchToolsPanel />);
    fireEvent.change(screen.getByLabelText('Older plugin'), { target: { value: 'Old.esp' } });
    fireEvent.change(screen.getByLabelText('Newer plugin'), { target: { value: 'New.esp' } });
    fireEvent.change(screen.getByLabelText('Empty patch'), { target: { value: 'Delta.esp' } });
    fireEvent.click(screen.getByText('Preview'));
    await screen.findByText('DRY RUN: delta');
    expect(host.CreateDeltaPatch).toHaveBeenCalledWith('Old.esp', 'New.esp', 'Delta.esp', false);
    fireEvent.click(screen.getByRole('button', { name: 'Create delta patch' }));
    await screen.findByText('Created delta patch');
    expect(host.CreateDeltaPatch).toHaveBeenLastCalledWith('Old.esp', 'New.esp', 'Delta.esp', true);
  });

  it('runs a batch remap list and lists each line and message', async () => {
    const host = installHost();
    render(<PatchToolsPanel />);
    fireEvent.change(screen.getByLabelText('Remap list'), { target: { value: '000800:A.esm,000800:B.esm' } });
    fireEvent.change(screen.getByLabelText('Patch plugin'), { target: { value: 'Patch.esp' } });
    fireEvent.click(screen.getByText('Preview list'));
    await screen.findByText(/Skipping line 3/);
    expect(screen.getByText(/Line 2: 000800:A.esm to 000800:B.esm -- DRY RUN: 1 record\(s\)/)).toBeTruthy();
    expect(host.BatchChangeReferencingRecords).toHaveBeenCalledWith('000800:A.esm,000800:B.esm', 'Patch.esp', false, 300);
  });
});
