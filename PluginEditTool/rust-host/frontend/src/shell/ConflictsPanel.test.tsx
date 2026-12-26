import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { Backend, ConflictEntry, ConflictMatrix } from '../core/backend';
import { DialogProvider } from '../core/dialogs';
import MainShell from './MainShell';

const pickPlugin = vi.hoisted(() => vi.fn());
const pickMergeOrder = vi.hoisted(() => vi.fn());
vi.mock('../core/useDialogs', async importOriginal => {
  const original = await importOriginal<typeof import('../core/useDialogs')>();
  return { ...original, useDialogs: () => ({ ...original.useDialogs(), pickPlugin, pickMergeOrder }) };
});

const entry = (FormKey: string, EditorID: string): ConflictEntry => ({
  FormKey, EditorID, Type: 'WEAP', Plugins: ['Master.esm', 'Later.esp'], Winner: 'Later.esp', InvolvesMod: false,
});
const all = [entry('000801:Master.esm', 'RecA'), entry('000802:Master.esm', 'RecB'),
  entry('000803:Master.esm', 'RecC'), entry('000804:Master.esm', 'RecD')];
const matrix = (FormKey: string, EditorID: string): ConflictMatrix => ({
  FormKey, EditorID, Type: 'WEAP', Winner: 'Later.esp', Plugins: ['Master.esm', 'Later.esp'], Rows: [], Level: 'conflict',
});

const getConflicts = vi.fn<Backend['GetConflicts']>();
const getMatrix = vi.fn<Backend['GetConflictMatrix']>();
const batch = vi.fn<Backend['CopyAsOverrideMany']>();
const mergedPatch = vi.fn<Backend['CreateMergedPatch']>();
const listMerge = vi.fn<Backend['CreateListMergePatch']>();

beforeEach(() => {
  vi.clearAllMocks();
  localStorage.clear();
  localStorage.setItem('fo4ide.onboarding.v1.done', '1');
  pickPlugin.mockResolvedValue({ target: 'Patch.esp', extra: '' });
  pickMergeOrder.mockReset().mockResolvedValue([]);
  getConflicts.mockReset().mockResolvedValue(JSON.stringify(all));
  getMatrix.mockReset().mockImplementation(async key => JSON.stringify(matrix(key, all.find(c => c.FormKey === key)?.EditorID ?? '')));
  batch.mockReset().mockResolvedValue(JSON.stringify({ total: 2, ok: 2, failed: 0 }));
  mergedPatch.mockReset().mockImplementation(async (_plugins, patch, apply) => apply
    ? `Merged patch ${patch}: forwarded 4 of 4 conflicting record(s). Ensure ${patch} loads last. SavePlugin to persist.`
    : `DRY RUN: 4 conflicting record(s) across 2 plugin(s) would be forwarded into ${patch}.`);
  listMerge.mockReset().mockImplementation(async (_plugins, patch, apply) => apply
    ? `List merge patch ${patch}: forwarded 2 of 2 merged list(s). Ensure ${patch} loads last. SavePlugin to persist.`
    : `DRY RUN: 2 list(s) would be merged into ${patch} (0 more already match their winner).`);
  vi.stubGlobal('chrome', { webview: { addEventListener: vi.fn(), removeEventListener: vi.fn(), hostObjects: { backend: {
    CopyAsOverrideMany: batch,
    CreateMergedPatch: mergedPatch,
    CreateListMergePatch: listMerge,
    GetConflicts: getConflicts,
    GetConflictMatrix: getMatrix,
    GetEditablePlugins: vi.fn(async () => '["Patch.esp"]'),
    GetContainmentPath: vi.fn(async () => '[]'),
    GetProblems: vi.fn(async () => '[]'),
    GetReferencedBy: vi.fn(async () => '[]'),
    GetDependencies: vi.fn(async () => '[]'),
    GetHistory: vi.fn(async () => '[]'),
  } } } });
});

afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

async function openConflicts() {
  localStorage.setItem('treeMode', 'conflicts');
  render(<DialogProvider><MainShell /></DialogProvider>);
  await screen.findByRole('checkbox', { name: 'RecA' });
}

const list = () => document.querySelector('.conflicts-list') as HTMLElement;
const row = (name: string) => screen.getByText(name).closest('.conflict-row') as HTMLElement;
const button = (name: RegExp) => screen.getByRole('button', { name }) as HTMLButtonElement;
const selected = (name: string) => row(name).classList.contains('selected');

describe('conflict list ModGroup hiding', () => {
  it('names the plugins a ModGroup hides on the count of a row', async () => {
    getConflicts.mockResolvedValue(JSON.stringify([
      { ...all[0], Plugins: ['Master.esm', 'Mid.esp', 'Later.esp'], HiddenByModGroup: ['Mid.esp'] }, all[1]]));
    await openConflicts();
    expect(row('RecA').querySelector('.conflict-count')?.getAttribute('title')).toBe('Hidden by a ModGroup: Mid.esp');
    expect(row('RecB').querySelector('.conflict-count')?.getAttribute('title')).toBeNull();
  });
});

describe('conflict list selection', () => {
  it('ctrl-click toggles one row and a plain click selects only that row', async () => {
    await openConflicts();
    fireEvent.click(row('RecA'), { ctrlKey: true });
    fireEvent.click(row('RecC'), { ctrlKey: true });
    expect(selected('RecA') && selected('RecC') && !selected('RecB')).toBe(true);
    expect(screen.getByText('2 selected')).toBeTruthy();
    fireEvent.click(row('RecA'), { ctrlKey: true });
    expect(selected('RecA')).toBe(false);
    fireEvent.click(row('RecB'));
    expect(selected('RecB') && !selected('RecC')).toBe(true);
    expect(screen.getByText('1 selected')).toBeTruthy();
  });

  it('shift-click selects the range from the last anchor', async () => {
    await openConflicts();
    fireEvent.click(row('RecA'));
    fireEvent.click(row('RecC'), { shiftKey: true });
    expect(['RecA', 'RecB', 'RecC'].every(selected) && !selected('RecD')).toBe(true);
    expect(screen.getByText('3 selected')).toBeTruthy();
  });

  it('a checkbox click toggles without clearing the other selected rows', async () => {
    await openConflicts();
    fireEvent.click(row('RecA'));
    fireEvent.click(row('RecB').querySelector('input') as HTMLInputElement);
    expect(selected('RecA') && selected('RecB')).toBe(true);
  });

  it('Escape clears the selection', async () => {
    await openConflicts();
    fireEvent.click(row('RecA'), { ctrlKey: true });
    fireEvent.click(row('RecB'), { ctrlKey: true });
    fireEvent.keyDown(list(), { key: 'Escape' });
    expect(screen.getByText('0 selected')).toBeTruthy();
    expect(['RecA', 'RecB'].some(selected)).toBe(false);
  });

  it('keeps the selection until an explicit Rescan drops the keys that disappeared', async () => {
    await openConflicts();
    fireEvent.click(row('RecA'), { ctrlKey: true });
    fireEvent.click(row('RecB'), { ctrlKey: true });
    getConflicts.mockResolvedValueOnce(JSON.stringify([all[0], all[2]]));
    fireEvent.click(button(/Rescan/));
    expect(await screen.findByText('1 selected')).toBeTruthy();
    expect(selected('RecA')).toBe(true);
  });

  it('copies the selected records through CopyAsOverrideMany and clears the selection on success', async () => {
    await openConflicts();
    fireEvent.click(row('RecC'));
    fireEvent.click(row('RecA'), { ctrlKey: true });
    fireEvent.click(button(/Copy selected/));
    await waitFor(() => expect(batch).toHaveBeenCalledWith(
      JSON.stringify([{ formKey: '000801:Master.esm', source: 'Later.esp' }, { formKey: '000803:Master.esm', source: 'Later.esp' }]),
      'Patch.esp', false, false,
    ));
    expect(await screen.findByText(/Copied 2\/2 into Patch.esp/)).toBeTruthy();
    expect(screen.getByText('0 selected')).toBeTruthy();
  });

  it('disables copy with a tooltip when nothing is selected', async () => {
    await openConflicts();
    expect(button(/Copy selected/).disabled).toBe(true);
    expect(button(/Copy selected/).title).toBe('Select at least one record to copy');
    fireEvent.click(row('RecA'));
    expect(button(/Copy selected/).disabled).toBe(false);
    expect(button(/Copy selected/).title).toBe('');
  });

  it('enables Compare Selected only for exactly two records and opens both in order', async () => {
    await openConflicts();
    expect(button(/Compare Selected/).disabled).toBe(true);
    expect(button(/Compare Selected/).title).toBe('Select exactly two records to compare');
    fireEvent.click(row('RecA'));
    expect(button(/Compare Selected/).disabled).toBe(true);
    fireEvent.click(row('RecC'), { ctrlKey: true });
    expect(button(/Compare Selected/).disabled).toBe(false);
    fireEvent.click(row('RecD'), { ctrlKey: true });
    expect(button(/Compare Selected/).disabled).toBe(true);
    fireEvent.click(row('RecD'), { ctrlKey: true });
    fireEvent.click(button(/Compare Selected/));
    await waitFor(() => expect(getMatrix).toHaveBeenCalledWith('000803:Master.esm'));
    const opened = getMatrix.mock.calls.map(([key]) => key);
    expect(opened.indexOf('000801:Master.esm')).toBeGreaterThanOrEqual(0);
    expect(opened.indexOf('000801:Master.esm')).toBeLessThan(opened.indexOf('000803:Master.esm'));
    expect(await screen.findByText('RecA', { selector: '.editor-tab-label' })).toBeTruthy();
    expect(await screen.findByText('RecC', { selector: '.editor-tab-label' })).toBeTruthy();
    expect(screen.queryByText('RecD', { selector: '.editor-tab-label' })).toBeNull();
  });

  it('drops the conflict list and its selection when the load order reloads', async () => {
    const summaries: Array<(raw: string) => void> = [];
    const summary = (plugins: string[]) => JSON.stringify({ TotalRecords: plugins.length, PluginCount: plugins.length, Plugins: plugins });
    vi.stubGlobal('chrome', { webview: { addEventListener: vi.fn(), removeEventListener: vi.fn(), hostObjects: {
      backend: {
        GetConflicts: getConflicts,
        GetRecordTypeIndex: vi.fn(async () => '[]'),
        GetLoadOrderSummary: vi.fn(() => new Promise<string>(resolve => { summaries.push(resolve); })),
      },
      appInterop: { GetPlugins: vi.fn(async () => '[]'), LoadDataFolder: vi.fn(async () => {}) },
    } } });
    await openConflicts();
    await waitFor(() => expect(summaries).toHaveLength(1));
    await act(async () => { summaries[0](summary(['Master.esm', 'Later.esp'])); });
    fireEvent.click(row('RecA'));
    expect(selected('RecA')).toBe(true);
    getConflicts.mockResolvedValueOnce(JSON.stringify([all[1]]));
    fireEvent.click(button(/Load Game \/ Mods/));
    fireEvent.click(await screen.findByRole('button', { name: 'Load Game Data' }));
    await waitFor(() => expect(summaries).toHaveLength(2));
    await act(async () => { summaries[1](summary(['Master.esm'])); });
    expect(await screen.findByRole('checkbox', { name: 'RecB' })).toBeTruthy();
    expect(screen.queryByRole('checkbox', { name: 'RecA' })).toBeNull();
    expect(screen.getByText('0 selected')).toBeTruthy();
  });
});

describe('conflict panel patch builders', () => {
  // Constraint, detects an apply that skips the dry run or the confirmation, or a status without the save and load-last advice.
  it('previews the merged patch, applies it after confirmation and tells the user to save and load it last', async () => {
    await openConflicts();
    fireEvent.click(button(/Build merged patch/));
    await waitFor(() => expect(mergedPatch).toHaveBeenCalledWith('', 'Patch.esp', false));
    expect(pickPlugin).toHaveBeenCalledWith(expect.objectContaining({ defaultTarget: 'MergedPatch.esp' }));
    expect(await screen.findByText(/DRY RUN: 4 conflicting record\(s\)/)).toBeTruthy();
    expect(mergedPatch).toHaveBeenCalledTimes(1);
    fireEvent.click(screen.getByRole('button', { name: 'Build' }));
    await waitFor(() => expect(mergedPatch).toHaveBeenLastCalledWith('', 'Patch.esp', true));
    expect(await screen.findByText(/forwarded 4 of 4 conflicting record\(s\)\. Save Patch\.esp .* load it last\./)).toBeTruthy();
    expect(listMerge).not.toHaveBeenCalled();
  });

  // Constraint, detects the list-merge button calling the merged-patch RPC or the wrong default file name.
  it('runs the leveled-list merge with its own default name and RPC', async () => {
    await openConflicts();
    fireEvent.click(button(/Build leveled-list merge/));
    await waitFor(() => expect(listMerge).toHaveBeenCalledWith('', 'Patch.esp', false, ''));
    expect(pickPlugin).toHaveBeenCalledWith(expect.objectContaining({ defaultTarget: 'LeveledListMerge.esp' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Build' }));
    await waitFor(() => expect(listMerge).toHaveBeenLastCalledWith('', 'Patch.esp', true, ''));
    expect(await screen.findByText(/forwarded 2 of 2 merged list\(s\)\. Save Patch\.esp .* load it last\./)).toBeTruthy();
    expect(mergedPatch).not.toHaveBeenCalled();
  });

  // Constraint, detects an apply that forwarded nothing still being reported with the save and load-last advice.
  it('an apply that forwarded nothing shows the reply without the save advice', async () => {
    listMerge.mockImplementation(async (_plugins, patch, apply) => apply
      ? `List merge patch ${patch}: forwarded 0 of 2 merged list(s). Ensure ${patch} loads last. SavePlugin to persist. 2 failed: 000800:Base.esm: already present in the patch.`
      : `DRY RUN: 2 list(s) would be merged into ${patch} (0 more already match their winner).`);
    await openConflicts();
    fireEvent.click(button(/Build leveled-list merge/));
    fireEvent.click(await screen.findByRole('button', { name: 'Build' }));
    expect(await screen.findByText(/forwarded 0 of 2 merged list\(s\)\. 2 failed/)).toBeTruthy();
    expect(screen.queryByText(/load it last/)).toBeNull();
  });

  // Constraint, detects a cancelled confirmation still applying the patch.
  it('cancelling the confirm dialog leaves the patch unchanged: only the dry run was called', async () => {
    await openConflicts();
    fireEvent.click(button(/Build leveled-list merge/));
    fireEvent.click(await screen.findByRole('button', { name: 'Cancel' }));
    expect(await screen.findByText('Build leveled-list merge cancelled -- Patch.esp was left unchanged.')).toBeTruthy();
    expect(listMerge).toHaveBeenCalledTimes(1);
    expect(listMerge).toHaveBeenCalledWith('', 'Patch.esp', false, '');
  });

  // Constraint, detects a cancelled picker still calling the backend.
  it('cancelling the target picker calls nothing', async () => {
    pickPlugin.mockResolvedValue(null);
    await openConflicts();
    fireEvent.click(button(/Build merged patch/));
    await waitFor(() => expect(pickPlugin).toHaveBeenCalled());
    expect(mergedPatch).not.toHaveBeenCalled();
  });

  // Constraint, detects a nothing-to-merge reply opening the confirm dialog or being applied.
  it('a reply that is not a dry run is shown as the status and nothing is applied', async () => {
    mergedPatch.mockResolvedValue('No records are touched by two or more of the 3 selected plugin(s); nothing to merge.');
    await openConflicts();
    fireEvent.click(button(/Build merged patch/));
    expect(await screen.findByText(/nothing to merge/)).toBeTruthy();
    expect(screen.queryByRole('button', { name: 'Build' })).toBeNull();
    expect(mergedPatch).toHaveBeenCalledTimes(1);
  });

  // Constraint, detects a failed dry run leaving the buttons disabled.
  it('a backend failure during the dry run is reported and leaves the buttons usable', async () => {
    listMerge.mockRejectedValue(new Error('ListMergePatchFailed: boom'));
    await openConflicts();
    fireEvent.click(button(/Build leveled-list merge/));
    expect(await screen.findByText(/Build leveled-list merge failed: .*boom/)).toBeTruthy();
    expect(button(/Build leveled-list merge/).disabled).toBe(false);
  });

  // Constraint, detects a chosen merge order that is dropped from the dry run or the apply call.
  it('passes the chosen merge order as a comma list on the dry run and the apply', async () => {
    pickMergeOrder.mockResolvedValue(['B.esp', 'A.esp']);
    await openConflicts();
    fireEvent.click(button(/Build leveled-list merge/));
    await waitFor(() => expect(listMerge).toHaveBeenCalledWith('', 'Patch.esp', false, 'B.esp,A.esp'));
    expect(pickMergeOrder).toHaveBeenCalledWith(expect.objectContaining({ exclude: 'Patch.esp' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Build' }));
    await waitFor(() => expect(listMerge).toHaveBeenLastCalledWith('', 'Patch.esp', true, 'B.esp,A.esp'));
  });

  // Constraint, detects a cancelled merge-order step still running the dry run.
  it('cancelling the merge-order step calls nothing', async () => {
    pickMergeOrder.mockResolvedValue(null);
    await openConflicts();
    fireEvent.click(button(/Build leveled-list merge/));
    await waitFor(() => expect(pickMergeOrder).toHaveBeenCalled());
    expect(listMerge).not.toHaveBeenCalled();
  });

  // Constraint, detects the merged-patch flow asking for an order, which that RPC does not take.
  it('the merged patch does not ask for a merge order', async () => {
    await openConflicts();
    fireEvent.click(button(/Build merged patch/));
    await waitFor(() => expect(mergedPatch).toHaveBeenCalled());
    expect(pickMergeOrder).not.toHaveBeenCalled();
  });
});
