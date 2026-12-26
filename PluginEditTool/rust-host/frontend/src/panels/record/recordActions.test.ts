import { act, renderHook } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import type { BulkTarget, ConflictFieldRow, ConflictMatrix } from '../../core/backend';
import { f2Edit, useRecordActions } from './recordActions';

const dialogs = vi.hoisted(() => ({ prompt: vi.fn(), pickPlugin: vi.fn(), confirm: vi.fn(), mergePlugins: vi.fn(), checkErrors: vi.fn() }));

vi.mock('../../core/useDialogs', () => ({
  useDialogs: () => ({ confirm: dialogs.confirm, prompt: dialogs.prompt, pickPlugin: dialogs.pickPlugin, compare: vi.fn(), mergePlugins: dialogs.mergePlugins, checkErrors: dialogs.checkErrors }),
}));

const matrix: ConflictMatrix = {
  FormKey: '000800:Patch.esp', EditorID: 'TestList', Type: 'LVLI', Winner: 'Patch.esp',
  Plugins: ['Patch.esp'], Rows: [], Level: '',
};

const CopyAsWrapper = vi.fn(async () => 'Copied 000800:Patch.esp as wrapper in Target.esp.');
const CopyElementToSelected = vi.fn(async () => JSON.stringify({ applied: 1, skipped: [], failures: [] }));
const RemoveElementFromSelected = vi.fn(async () => JSON.stringify({ applied: 1, skipped: [], failures: [] }));
const ResetElement = vi.fn(async () => 'Reset.');
const ChangeElementMember = vi.fn(async () => 'Switched.');
const onReload = vi.fn(async () => {});
const InjectFormsIntoMaster = vi.fn(async (_plugin: string, _master: string, _start: string, apply: boolean) =>
  apply ? 'Injected 2 record(s) from Patch.esp into Target.esp.' : 'DRY RUN: would inject 2 of 2 record(s) of Patch.esp into Target.esp.');
const MastersList = vi.fn(async () => JSON.stringify({
  pluginName: 'Patch.esp',
  masters: [{ index: 0, name: 'Target.esp', size: 1, used: true }],
  light: false,
}));
const CreateFullMergedPatch = vi.fn<(plugins: string, patch: string, apply: boolean) => Promise<string>>(async () => 'Merged patch Out.esp: 1 record(s) merged');
const CreateMergedPatch = vi.fn<(plugins: string, patch: string, apply: boolean) => Promise<string>>(async () => 'Merged patch Out.esp: forwarded 1 of 1');
const MergePlugins = vi.fn<(sources: string, target: string, apply: boolean) => Promise<string>>(async () => 'Merged plugins into Out.esp: ok');
const GetActivePlugins = vi.fn(async () => JSON.stringify([{ Name: 'B.esp', LoadOrder: 2 }, { Name: 'A.esp', LoadOrder: 1 }]));
const ExportPluginText = vi.fn<(plugin: string, dir: string, labels: boolean) => Promise<string>>(async () => 'Exported Patch.esp.');
const ImportPluginText = vi.fn<(dir: string, out: string, overwrite: boolean) => Promise<string>>(async () => 'Rebuilt Out.esp.');
const setStatus = vi.fn();
const closeMenu = vi.fn();

const setErrorStr = vi.fn();
const source: BulkTarget = { plugin: 'Patch.esp', formKey: '000800:Patch.esp' };
const other: BulkTarget = { plugin: 'Other.esp', formKey: '000801:Other.esp' };

function renderActions(selected: BulkTarget[] = []) {
  return renderHook(() => useRecordActions({
    matrix, editablePlugins: ['Target.esp'], closeMenu, setStatus, onReload, selected, setErrorStr,
  })).result;
}

const SetPlacedReferencesPersistent = vi.fn(async () => JSON.stringify({ persistent: true, requested: 3, changed: 2 }));
const refrMatrix: ConflictMatrix = { ...matrix, Type: 'REFR', FormKey: '000800:Base.esm' };

function renderPlacedActions(selected: BulkTarget[], selectedTypes: string[], editablePlugins = ['Patch.esp'], current = refrMatrix) {
  return renderHook(() => useRecordActions({
    matrix: current, editablePlugins, closeMenu, setStatus, onReload, selected, selectedTypes, setErrorStr,
  })).result;
}

beforeEach(() => {
  vi.stubGlobal('chrome', { webview: { hostObjects: {
    backend: { MergePlugins, CreateFullMergedPatch, CreateMergedPatch, GetActivePlugins, CopyAsWrapper, CopyElementToSelected, RemoveElementFromSelected, InjectFormsIntoMaster, ResetElement, ChangeElementMember, ExportPluginText, ImportPluginText },
    masters: { List: MastersList },
    cell: { SetPlacedReferencesPersistent },
  } } });
  dialogs.pickPlugin.mockResolvedValue({ target: 'Target.esp', extra: '' });
  dialogs.confirm.mockResolvedValue(true);
});

afterEach(() => {
  vi.unstubAllGlobals();
  vi.clearAllMocks();
});

it('sends the source, FormKey, target and trimmed EditorID to CopyAsWrapper', async () => {
  dialogs.prompt.mockResolvedValue('  WrapList ');
  const result = renderActions();

  await act(async () => { await result.current.copyAsWrapperInto(0); });

  expect(CopyAsWrapper).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 'Target.esp', 'WrapList');
  expect(onReload).toHaveBeenCalled();
});

it('refuses a wrapped EditorID equal to the source EditorID, ignoring case', async () => {
  dialogs.prompt.mockResolvedValue(null);
  const result = renderActions();

  await act(async () => { await result.current.copyAsWrapperInto(0); });

  const { validate } = dialogs.prompt.mock.calls[0][0];
  expect(validate('testlist')).toContain('an EditorID different from TestList');
  expect(validate('  TESTLIST ')).toContain('an EditorID different from TestList');
  expect(validate('WrapList')).toBeNull();
  expect(validate('')).toBeNull();
  expect(CopyAsWrapper).not.toHaveBeenCalled();
});

it('reports a LOSES wrapper result as not copied', async () => {
  dialogs.prompt.mockResolvedValue('WrapList');
  CopyAsWrapper.mockResolvedValueOnce('LOSES: Target.esp loads before Other.esp, which also override 000800:Patch.esp.');
  const result = renderActions();

  await act(async () => { await result.current.copyAsWrapperInto(0); });

  expect(setStatus).toHaveBeenLastCalledWith('Not copied -- Target.esp loads before Other.esp, which also override 000800:Patch.esp.');
});

it('sends null when the wrapped EditorID is blank', async () => {
  dialogs.prompt.mockResolvedValue('   ');
  const result = renderActions();

  await act(async () => { await result.current.copyAsWrapperInto(0); });

  expect(CopyAsWrapper).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 'Target.esp', null);
});

it('does nothing when the target picker is cancelled', async () => {
  dialogs.pickPlugin.mockResolvedValue(null);
  const result = renderActions();

  await act(async () => { await result.current.copyAsWrapperInto(0); });

  expect(dialogs.prompt).not.toHaveBeenCalled();
  expect(CopyAsWrapper).not.toHaveBeenCalled();
  expect(onReload).not.toHaveBeenCalled();
});

it('does nothing when the EditorID prompt is cancelled', async () => {
  dialogs.prompt.mockResolvedValue(null);
  const result = renderActions();

  await act(async () => { await result.current.copyAsWrapperInto(0); });

  expect(CopyAsWrapper).not.toHaveBeenCalled();
  expect(onReload).not.toHaveBeenCalled();
  expect(setStatus).not.toHaveBeenCalledWith('Creating wrapper…');
});

it('reports a backend failure and does not reload', async () => {
  dialogs.prompt.mockResolvedValue('W');
  CopyAsWrapper.mockRejectedValueOnce(new Error('disk full'));
  const result = renderActions();

  await act(async () => { await result.current.copyAsWrapperInto(0); });

  expect(setStatus).toHaveBeenLastCalledWith('Copy failed: disk full');
  expect(onReload).not.toHaveBeenCalled();
});

it('checkForErrors opens the results dialog and scopes the backend call to the record or its type', async () => {
  const CheckForErrors = vi.fn(async () => '[]');
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { CopyAsWrapper, CheckForErrors } } } });
  const onOpenRecord = vi.fn();
  const result = renderHook(() => useRecordActions({
    matrix, editablePlugins: [], closeMenu, setStatus, onReload, onOpenRecord,
  })).result;

  await act(async () => { await result.current.checkForErrors(0); });

  const request = dialogs.checkErrors.mock.lastCall?.[0];
  expect(request).toMatchObject({ plugin: 'Patch.esp', record: { formKey: '000800:Patch.esp', type: 'LVLI' }, onOpenRecord });
  await request.run({});
  await request.run({ formKey: '000800:Patch.esp' });
  await request.run({ signature: 'LVLI' });
  expect(CheckForErrors).toHaveBeenNthCalledWith(1, 'Patch.esp', 500, '', '');
  expect(CheckForErrors).toHaveBeenNthCalledWith(2, 'Patch.esp', 500, '000800:Patch.esp', '');
  expect(CheckForErrors).toHaveBeenNthCalledWith(3, 'Patch.esp', 500, '', 'LVLI');
});

it('checkForErrors offers Make persistent for an editable plugin and marks the targets in that plugin', async () => {
  const CheckForErrors = vi.fn(async () => '[]');
  const onPluginsChanged = vi.fn();
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { CheckForErrors }, cell: { SetPlacedReferencesPersistent } } } });
  const result = renderHook(() => useRecordActions({
    matrix, editablePlugins: ['Patch.esp'], closeMenu, setStatus, onReload, onPluginsChanged,
  })).result;

  await act(async () => { await result.current.checkForErrors(0); });

  const request = dialogs.checkErrors.mock.lastCall?.[0];
  expect(await request.makePersistent(['000900:Base.esm', '000901:Base.esm']))
    .toBe('2 reference(s) marked Persistent in Patch.esp, 1 already were.');
  expect(SetPlacedReferencesPersistent).toHaveBeenLastCalledWith(['000900:Base.esm', '000901:Base.esm'], 'Patch.esp', true);
  expect(onPluginsChanged).toHaveBeenCalled();
  expect(onReload).toHaveBeenCalled();
});

it('checkForErrors offers no Make persistent for a plugin that is not editable', async () => {
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { CheckForErrors: vi.fn(async () => '[]') }, cell: { SetPlacedReferencesPersistent } } } });
  const result = renderHook(() => useRecordActions({ matrix, editablePlugins: [], closeMenu, setStatus, onReload })).result;
  await act(async () => { await result.current.checkForErrors(0); });
  expect(dialogs.checkErrors.mock.lastCall?.[0].makePersistent).toBeUndefined();
});

it('checkForErrors from the plugin menu offers no record scope', async () => {
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { CheckForErrors: vi.fn(async () => '[]') } } } });
  const pluginOnly = { ...matrix, FormKey: '', Type: '' };
  const result = renderHook(() => useRecordActions({ matrix: pluginOnly, editablePlugins: [], closeMenu, setStatus, onReload })).result;
  await act(async () => { await result.current.checkForErrors(0); });
  expect(dialogs.checkErrors.mock.lastCall?.[0].record).toBeUndefined();
});

it('savePlugin shows a sentence, not the backend JSON, and refreshes the plugin list', async () => {
  const SavePlugin = vi.fn(async () => '{"ok":true,"plugin":"Patch.esp","path":"C:\\\\Out\\\\Patch.esp"}');
  const onPluginsChanged = vi.fn();
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { SavePlugin } } } });
  const result = renderHook(() => useRecordActions({ matrix, editablePlugins: ['Patch.esp'], closeMenu, setStatus, onReload, onPluginsChanged })).result;
  await act(async () => { await result.current.savePlugin(0); });
  expect(setStatus).toHaveBeenLastCalledWith('Saved Patch.esp to C:\\Out\\Patch.esp.');
  expect(onPluginsChanged).toHaveBeenCalled();
});

it('sends the dry run and then the applied inject with the same master and start', async () => {
  dialogs.prompt.mockResolvedValueOnce('Target.esp').mockResolvedValueOnce('000A00');
  dialogs.confirm.mockResolvedValueOnce(true);
  const result = renderActions();

  await act(async () => { await result.current.injectIntoMaster(0); });

  expect(InjectFormsIntoMaster).toHaveBeenNthCalledWith(1, 'Patch.esp', 'Target.esp', '000A00', false);
  expect(InjectFormsIntoMaster).toHaveBeenNthCalledWith(2, 'Patch.esp', 'Target.esp', '000A00', true);
  expect(setStatus).toHaveBeenLastCalledWith('Injected 2 record(s) from Patch.esp into Target.esp.');
  expect(onReload).toHaveBeenCalled();
});

it('stops after the dry run when the inject confirmation is declined', async () => {
  dialogs.prompt.mockResolvedValueOnce('Target.esp').mockResolvedValueOnce('000A00');
  dialogs.confirm.mockResolvedValueOnce(false);
  const result = renderActions();

  await act(async () => { await result.current.injectIntoMaster(0); });

  expect(InjectFormsIntoMaster).toHaveBeenCalledTimes(1);
  expect(InjectFormsIntoMaster).toHaveBeenCalledWith('Patch.esp', 'Target.esp', '000A00', false);
  expect(onReload).not.toHaveBeenCalled();
});

it('does not open the inject prompts for a plugin with no masters', async () => {
  MastersList.mockResolvedValueOnce(JSON.stringify({ pluginName: 'Patch.esp', masters: [], light: false }));
  const result = renderActions();

  await act(async () => { await result.current.injectIntoMaster(0); });

  expect(dialogs.prompt).not.toHaveBeenCalled();
  expect(InjectFormsIntoMaster).not.toHaveBeenCalled();
  expect(setStatus).toHaveBeenLastCalledWith('Patch.esp has no masters to inject into.');
});

it('f2Edit fires only for a plain F2 or Enter on the element itself', () => {
  const edit = vi.fn();
  const p = f2Edit(edit);
  const el = {};
  const preventDefault = vi.fn();

  p.onKeyDown({ key: 'F2', target: el, currentTarget: el, preventDefault } as never);
  expect(edit).toHaveBeenCalledOnce();
  expect(preventDefault).toHaveBeenCalledOnce();

  p.onKeyDown({ key: 'F2', target: {}, currentTarget: el, preventDefault } as never);
  p.onKeyDown({ key: 'Enter', target: el, currentTarget: el, preventDefault, ctrlKey: true } as never);
  p.onKeyDown({ key: 'a', target: el, currentTarget: el, preventDefault } as never);
  expect(edit).toHaveBeenCalledOnce();
  expect(preventDefault).toHaveBeenCalledOnce();

  p.onKeyDown({ key: 'Enter', target: el, currentTarget: el, preventDefault } as never);
  expect(edit).toHaveBeenCalledTimes(2);
  expect(p.tabIndex).toBe(-1);
});

const subrecordRow = { Field: 'Authoring\\ICON[0]', DisplayLabel: 'Icon' } as ConflictFieldRow;

it('sends the element path and every selected record except the source to CopyElementToSelected', async () => {
  const result = renderActions([source, other]);

  await act(async () => { await result.current.copyElementToSelected(0, subrecordRow); });

  expect(CopyElementToSelected).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 'Authoring\\ICON[0]', JSON.stringify([other]));
  expect(onReload).toHaveBeenCalledTimes(1);
});

it('sends the same targets to RemoveElementFromSelected after confirmation', async () => {
  const result = renderActions([source, other]);

  await act(async () => { await result.current.removeElementFromSelected(0, subrecordRow); });

  expect(dialogs.confirm).toHaveBeenCalled();
  expect(RemoveElementFromSelected).toHaveBeenCalledWith('Authoring\\ICON[0]', JSON.stringify([other]));
  expect(onReload).toHaveBeenCalledTimes(1);
});

it('never calls the bridge when the source is the only selected record', async () => {
  dialogs.confirm.mockResolvedValue(false);
  const result = renderActions([source]);

  await act(async () => { await result.current.copyElementToSelected(0, subrecordRow); });
  await act(async () => { await result.current.removeElementFromSelected(0, subrecordRow); });

  expect(CopyElementToSelected).not.toHaveBeenCalled();
  expect(RemoveElementFromSelected).not.toHaveBeenCalled();
});

it('lists per-record failures from a bulk copy in the error line', async () => {
  CopyElementToSelected.mockResolvedValueOnce(JSON.stringify({
    applied: 1, skipped: [], failures: [{ plugin: 'Other.esp', formKey: '000801:Other.esp', reason: 'ElementLinkNeedsMaster: x' }],
  }));
  const result = renderActions([source, other]);

  await act(async () => { await result.current.copyElementToSelected(0, subrecordRow); });

  expect(setErrorStr).toHaveBeenCalledWith(expect.stringContaining('1 of 2 records could not be copied:'));
  expect(setErrorStr).toHaveBeenCalledWith(expect.stringContaining('Other.esp 000801:Other.esp: ElementLinkNeedsMaster: x'));
});

it('feeds the merge dialog the load order and sends the picked sources to MergePlugins, then reloads', async () => {
  dialogs.mergePlugins.mockImplementation(async req => {
    expect(await req.loadPlugins()).toEqual(['A.esp', 'B.esp']);
    return req.run(['A.esp', 'B.esp'], 'Out.esp', true);
  });
  const result = renderActions();

  await act(async () => { await result.current.mergePlugins(); });

  expect(MergePlugins).toHaveBeenCalledWith('A.esp,B.esp', 'Out.esp', true);
  expect(setStatus).toHaveBeenCalledWith('Merged plugins into Out.esp: ok');
  expect(onReload).toHaveBeenCalledTimes(1);
});

it('sends the picked sources to CreateFullMergedPatch for the list-merge patch and labels the dialog', async () => {
  dialogs.mergePlugins.mockImplementation(async req => {
    expect(req.title).toBe('Merged patch (list merge)');
    expect(req.previewOk).toBe('DRY RUN:');
    return req.run(['A.esp', 'B.esp'], 'Out.esp', true);
  });
  const result = renderActions();

  await act(async () => { await result.current.mergedPatchListMerge(); });

  expect(CreateFullMergedPatch).toHaveBeenCalledWith('A.esp,B.esp', 'Out.esp', true);
  expect(CreateMergedPatch).not.toHaveBeenCalled();
  expect(MergePlugins).not.toHaveBeenCalled();
  expect(setStatus).toHaveBeenCalledWith('Merged patch Out.esp: 1 record(s) merged');
  expect(onReload).toHaveBeenCalledTimes(1);
});

it('keeps the winners-forward patch on CreateMergedPatch', async () => {
  dialogs.mergePlugins.mockImplementation(async req => {
    expect(req.title).toBe('Merged patch (winners forward)');
    return req.run(['A.esp', 'B.esp'], 'Out.esp', false);
  });
  const result = renderActions();

  await act(async () => { await result.current.mergedPatchWinnersForward(); });

  expect(CreateMergedPatch).toHaveBeenCalledWith('A.esp,B.esp', 'Out.esp', false);
  expect(CreateFullMergedPatch).not.toHaveBeenCalled();
});

it('leaves the status and the record view alone when the merge dialog is cancelled', async () => {
  dialogs.mergePlugins.mockResolvedValue(null);
  const result = renderActions();

  await act(async () => { await result.current.mergePlugins(); });

  expect(MergePlugins).not.toHaveBeenCalled();
  expect(setStatus).not.toHaveBeenCalled();
  expect(onReload).not.toHaveBeenCalled();
});

it('Quick Auto Clean runs UDR before ITM, repeats while a pass changes something, and stops at 3 passes', async () => {
  const calls: string[] = [];
  const RemoveIdenticalToMaster = vi.fn(async (_p: string, apply: boolean) => {
    calls.push(apply ? 'itm-apply' : 'itm-preview');
    return apply ? 'Removed 3 identical-to-master record(s) from A.esp.' : 'DRY RUN: 3 identical-to-master record(s).';
  });
  const CleanPlugin = vi.fn(async () => { calls.push('udr'); return 'Cleaned A.esp: undeleted + disabled 2 record(s).'; });
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { RemoveIdenticalToMaster, CleanPlugin } } } });
  const result = renderActions();

  await act(async () => { await result.current.quickAutoClean(0); });

  expect(calls).toEqual(['itm-preview', 'udr', 'itm-apply', 'udr', 'itm-apply', 'udr', 'itm-apply']);
  expect(setStatus).toHaveBeenLastCalledWith(expect.stringContaining('Pass 3: UDR: Cleaned A.esp: undeleted + disabled 2 record(s). | ITM: Removed 3'));
  expect(onReload).toHaveBeenCalled();
});

it('Quick Auto Clean stops after one pass when UDR and ITM change nothing', async () => {
  const RemoveIdenticalToMaster = vi.fn(async (_p: string, apply: boolean) =>
    apply ? 'Removed 0 identical-to-master record(s) from A.esp.' : 'No identical-to-master records in A.esp (5 record(s) checked).');
  const CleanPlugin = vi.fn(async () => 'Cleaned A.esp: undeleted + disabled 0 record(s).');
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { RemoveIdenticalToMaster, CleanPlugin } } } });
  const result = renderActions();

  await act(async () => { await result.current.quickAutoClean(0); });

  expect(CleanPlugin).toHaveBeenCalledTimes(1);
  expect(RemoveIdenticalToMaster).toHaveBeenCalledTimes(2);
  expect(setStatus).toHaveBeenLastCalledWith('UDR: Cleaned A.esp: undeleted + disabled 0 record(s). | ITM: Removed 0 identical-to-master record(s) from A.esp.');
});

it('Quick Auto Clean runs a second pass only when the first one changed something', async () => {
  let udrRuns = 0;
  const RemoveIdenticalToMaster = vi.fn(async (_p: string, apply: boolean) =>
    apply ? 'Removed 0 identical-to-master record(s) from A.esp.' : 'No identical-to-master records in A.esp (5 record(s) checked).');
  const CleanPlugin = vi.fn(async () => `Cleaned A.esp: undeleted + disabled ${udrRuns++ === 0 ? 1 : 0} record(s).`);
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { RemoveIdenticalToMaster, CleanPlugin } } } });
  const result = renderActions();

  await act(async () => { await result.current.quickAutoClean(0); });

  expect(CleanPlugin).toHaveBeenCalledTimes(2);
});

it('Quick Auto Clean still runs UDR when ITM is refused for a localized plugin', async () => {
  const RemoveIdenticalToMaster = vi.fn(async () => {
    throw new Error('CleanPluginFailed: a localized plugin is not cleaned of identical records: equal string IDs can name different text');
  });
  const CleanPlugin = vi.fn(async () => 'Cleaned A.esp: undeleted + disabled 0 record(s).');
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { RemoveIdenticalToMaster, CleanPlugin } } } });
  const result = renderActions();

  await act(async () => { await result.current.quickAutoClean(0); });

  expect(CleanPlugin).toHaveBeenCalledTimes(1);
  expect(setStatus).toHaveBeenLastCalledWith('UDR: Cleaned A.esp: undeleted + disabled 0 record(s). | ITM: ITM skipped: the plugin is localized.');
});

it('Quick Auto Clean changes nothing when the confirmation is declined', async () => {
  const RemoveIdenticalToMaster = vi.fn(async () => 'DRY RUN: would remove 1 identical-to-master record(s).');
  const CleanPlugin = vi.fn(async () => 'x');
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { RemoveIdenticalToMaster, CleanPlugin } } } });
  dialogs.confirm.mockResolvedValue(false);
  const result = renderActions();

  await act(async () => { await result.current.quickAutoClean(0); });

  expect(RemoveIdenticalToMaster).toHaveBeenCalledTimes(1);
  expect(CleanPlugin).not.toHaveBeenCalled();
});

it('Quick Auto Clean does not run ITM when UDR fails', async () => {
  const RemoveIdenticalToMaster = vi.fn(async () => 'DRY RUN: 1 identical-to-master record(s).');
  const CleanPlugin = vi.fn(async () => { throw new Error('write failed'); });
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { RemoveIdenticalToMaster, CleanPlugin } } } });
  const result = renderActions();

  await act(async () => { await result.current.quickAutoClean(0); });

  expect(RemoveIdenticalToMaster).toHaveBeenCalledTimes(1);
  expect(setStatus).toHaveBeenLastCalledWith('Quick Auto Clean failed: write failed');
});

const faceGenResult = (npcs: { formKey: string; state: string; error?: string }[], filesWritten = 0) => JSON.stringify({ outputDir: 'D:/Data', filesWritten, npcs });

it('exports FaceGen once per plugin for the record and the selected NPCs', async () => {
  const ExportFaceGen = vi.fn(async (_plugin: string, keys: string) =>
    faceGenResult(JSON.parse(keys).map((formKey: string) => ({ formKey, state: 'missing' })), 3));
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { ExportFaceGen } } } });
  const result = renderActions([source, other]);

  await act(async () => { await result.current.exportFaceGen(0, 'selected'); });

  expect(ExportFaceGen).toHaveBeenCalledTimes(2);
  expect(ExportFaceGen).toHaveBeenCalledWith('Patch.esp', JSON.stringify(['000800:Patch.esp']), '');
  expect(ExportFaceGen).toHaveBeenCalledWith('Other.esp', JSON.stringify(['000801:Other.esp']), '');
  expect(setStatus).toHaveBeenCalledWith('FaceGen exported: 2 NPC(s), 2 missing, 0 stale, 0 current, 6 file(s) written.');
});

it('exports FaceGen for a whole plugin with an empty key list', async () => {
  const ExportFaceGen = vi.fn(async () => faceGenResult([{ formKey: '000800:Patch.esp', state: 'current' }]));
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { ExportFaceGen } } } });
  const result = renderActions([other]);

  await act(async () => { await result.current.exportFaceGen(0, 'plugin'); });

  expect(ExportFaceGen).toHaveBeenCalledOnce();
  expect(ExportFaceGen).toHaveBeenCalledWith('Patch.esp', '', '');
});

it('lists FaceGen failures and states from the status check without exporting', async () => {
  const FaceGenStatus = vi.fn(async () => faceGenResult([
    { formKey: '000800:Patch.esp', state: 'stale' },
    { formKey: '000802:Patch.esp', state: 'error', error: 'not an NPC_ record' },
  ]));
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { FaceGenStatus } } } });
  const result = renderActions();

  await act(async () => { await result.current.faceGenStatus(0, 'selected'); });

  expect(FaceGenStatus).toHaveBeenCalledWith('Patch.esp', JSON.stringify(['000800:Patch.esp']));
  expect(setErrorStr).toHaveBeenCalledWith('1 of 2 NPCs could not be checked or exported:\n000802:Patch.esp: not an NPC_ record');
  expect(setStatus).toHaveBeenCalledWith('FaceGen checked: 2 NPC(s), 0 missing, 1 stale, 0 current, 1 failed -- see the error list.');
});

it('reports the earlier plugins when a later FaceGen call throws', async () => {
  const ExportFaceGen = vi.fn(async (plugin: string, keys: string) => {
    if (plugin === 'Other.esp') throw new Error('disk full');
    return faceGenResult(JSON.parse(keys).map((formKey: string) => ({ formKey, state: 'missing' })), 3);
  });
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { ExportFaceGen } } } });
  const result = renderActions([source, other]);

  await act(async () => { await result.current.exportFaceGen(0, 'selected'); });

  expect(setErrorStr).toHaveBeenCalledWith('These plugins failed entirely:\nOther.esp: disk full');
  expect(setStatus).toHaveBeenCalledWith('FaceGen exported: 1 NPC(s), 1 missing, 0 stale, 0 current, 3 file(s) written, 1 plugin(s) failed -- see the error list.');
});

const structRow = { Field: 'Subrecords\\INTV[0]', DisplayLabel: 'Created Object Count' } as ConflictFieldRow;

it('asks before resetting a structure and does nothing when declined', async () => {
  const result = renderActions();
  dialogs.confirm.mockResolvedValueOnce(false);
  await act(async () => { await result.current.elementAction('reset', structRow, 0); });
  expect(ResetElement).not.toHaveBeenCalled();
  await act(async () => { await result.current.elementAction('reset', structRow, 0); });
  expect(ResetElement).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, structRow.Field);
  expect(onReload).toHaveBeenCalled();
});

it('asks before switching a union member and does nothing when declined', async () => {
  const result = renderActions();
  dialogs.confirm.mockClear();
  dialogs.confirm.mockResolvedValueOnce(false);
  await act(async () => { await result.current.elementAction('nextMember', structRow, 0); });
  expect(ChangeElementMember).not.toHaveBeenCalled();
  await act(async () => { await result.current.elementAction('nextMember', structRow, 0); });
  await act(async () => { await result.current.elementAction('previousMember', structRow, 0); });
  expect(ChangeElementMember).toHaveBeenNthCalledWith(1, 'Patch.esp', matrix.FormKey, structRow.Field, 1);
  expect(ChangeElementMember).toHaveBeenNthCalledWith(2, 'Patch.esp', matrix.FormKey, structRow.Field, -1);
  expect(dialogs.confirm).toHaveBeenCalledTimes(3);
});

it('sends the current and every selected placed reference to SetPlacedReferencesPersistent in one call, then reloads', async () => {
  const picked: BulkTarget[] = [{ plugin: 'Base.esm', formKey: '000800:Base.esm' }, { plugin: 'Base.esm', formKey: '000801:Base.esm' }];
  const result = renderPlacedActions(picked, ['REFR', 'ACHR']);
  await act(async () => { await result.current.markPlacedPersistent(0, true); });
  expect(SetPlacedReferencesPersistent).toHaveBeenCalledTimes(1);
  expect(SetPlacedReferencesPersistent).toHaveBeenCalledWith(['000800:Base.esm', '000801:Base.esm'], 'Patch.esp', true);
  expect(setStatus).toHaveBeenLastCalledWith('2 reference(s) marked Persistent, 1 already were.');
  expect(onReload).toHaveBeenCalledTimes(1);
});

it('opens the patch session and passes its id when marking references persistent', async () => {
  const OpenPlugin = vi.fn(async () => JSON.stringify({ sessionId: 7 }));
  const CheckForErrors = vi.fn(async () => '[]');
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { OpenPlugin, CheckForErrors }, cell: { SetPlacedReferencesPersistent } } } });
  const result = renderPlacedActions([], []);
  await act(async () => { await result.current.markPlacedPersistent(0, true); });
  expect(OpenPlugin).toHaveBeenCalledWith('Patch.esp');
  expect(SetPlacedReferencesPersistent).toHaveBeenLastCalledWith(['000800:Base.esm'], 'Patch.esp', true, 7);
  await act(async () => { await result.current.checkForErrors(0); });
  await dialogs.checkErrors.mock.lastCall?.[0].makePersistent(['000900:Base.esm']);
  expect(SetPlacedReferencesPersistent).toHaveBeenLastCalledWith(['000900:Base.esm'], 'Patch.esp', true, 7);
});

it('does not mark references when the patch session cannot be opened', async () => {
  const OpenPlugin = vi.fn(async () => JSON.stringify({ error: 'Plugin is not loaded' }));
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { OpenPlugin }, cell: { SetPlacedReferencesPersistent } } } });
  const result = renderPlacedActions([], []);
  await act(async () => { await result.current.markPlacedPersistent(0, true); });
  expect(SetPlacedReferencesPersistent).not.toHaveBeenCalled();
  expect(setStatus).toHaveBeenLastCalledWith('Mark Persistent failed: Plugin is not loaded');
});

it('sends persistent false for Mark Temporary', async () => {
  const result = renderPlacedActions([], []);
  await act(async () => { await result.current.markPlacedPersistent(0, false); });
  expect(SetPlacedReferencesPersistent).toHaveBeenCalledWith(['000800:Base.esm'], 'Patch.esp', false);
});

it('reports a Mark Persistent failure and does not reload', async () => {
  SetPlacedReferencesPersistent.mockRejectedValueOnce(new Error('PlacedReferenceDeleted'));
  const result = renderPlacedActions([], []);
  await act(async () => { await result.current.markPlacedPersistent(0, true); });
  expect(setStatus).toHaveBeenLastCalledWith(expect.stringContaining('Mark Persistent failed'));
  expect(onReload).not.toHaveBeenCalled();
});

it('allows Mark Persistent only when every selected record is a placed reference and the column plugin is editable', () => {
  expect(renderPlacedActions([], ['REFR', 'PGRE']).current.selectedAllPlaced).toBe(true);
  expect(renderPlacedActions([], ['REFR', 'WEAP']).current.selectedAllPlaced).toBe(false);
  expect(renderPlacedActions([], [], ['Patch.esp'], matrix).current.selectedAllPlaced).toBe(false);
  expect(renderPlacedActions([], []).current.canMarkPlaced(0)).toBe(true);
  expect(renderPlacedActions([], [], ['Other.esp']).current.canMarkPlaced(0)).toBe(false);
});

it('copy as override (with overwriting) sends overwrite=true on the first call and never asks the EXISTS question', async () => {
  const CopyAsOverride = vi.fn(async () => 'Replaced 000800:Patch.esp in Target.esp.');
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { CopyAsOverride } } } });
  const result = renderActions();

  await act(async () => { await result.current.copyAsOverrideInto(0, true); });

  expect(CopyAsOverride).toHaveBeenCalledTimes(1);
  expect(CopyAsOverride).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 'Target.esp', true);
  expect(dialogs.confirm).not.toHaveBeenCalled();
  expect(dialogs.pickPlugin.mock.calls[0][0].title).toBe('Copy as override (with overwriting) into');
});

it('plain copy as override still sends overwrite=false', async () => {
  const CopyAsOverride = vi.fn(async () => 'Copied.');
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { CopyAsOverride } } } });
  const result = renderActions();

  await act(async () => { await result.current.copyAsOverrideInto(0); });

  expect(CopyAsOverride).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 'Target.esp', false);
});

it('overwriting copy keeps the LOSES confirm and carries overwrite=true into the retry', async () => {
  const CopyAsOverride = vi.fn()
    .mockResolvedValueOnce('LOSES: Target.esp loads before Other.esp.')
    .mockResolvedValueOnce('Replaced.');
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { CopyAsOverride } } } });
  const result = renderActions();

  await act(async () => { await result.current.copyAsOverrideInto(0, true); });

  expect(dialogs.confirm).toHaveBeenCalledTimes(1);
  expect(CopyAsOverride).toHaveBeenNthCalledWith(2, 'Patch.esp', '000800:Patch.esp', 'Target.esp', true, true);
});

it('deep copy as override (with overwriting) applies with overwrite=true and skips the EXISTS question', async () => {
  const DeepCopyAsOverride = vi.fn(async (_s: string, _id: string, _t: string, apply: boolean) =>
    apply ? 'Deep-copied 3 records.' : 'DRY RUN: would copy 3 records.');
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { DeepCopyAsOverride } } } });
  const result = renderActions();

  await act(async () => { await result.current.deepCopyAsOverride(0, true); });

  expect(DeepCopyAsOverride).toHaveBeenNthCalledWith(1, 'Patch.esp', '000800:Patch.esp', 'Target.esp', false, true);
  expect(DeepCopyAsOverride).toHaveBeenNthCalledWith(2, 'Patch.esp', '000800:Patch.esp', 'Target.esp', true, true);
  expect(setStatus).toHaveBeenLastCalledWith('Deep-copied 3 records.');
});

it('deep copy over the default limit applies with the maxRecords the dry run asks for', async () => {
  const DeepCopyAsOverride = vi.fn(async (_s: string, _id: string, _t: string, apply: boolean) =>
    apply ? 'Deep-copied 250 records.' : 'DRY RUN: would copy 250 records. Pass max_records=250 or more to allow it.');
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { DeepCopyAsOverride } } } });
  const result = renderActions();

  await act(async () => { await result.current.deepCopyAsOverride(0); });

  expect(dialogs.confirm).toHaveBeenCalledWith(expect.objectContaining({ confirmLabel: 'Copy all 250 records' }));
  expect(DeepCopyAsOverride).toHaveBeenNthCalledWith(2, 'Patch.esp', '000800:Patch.esp', 'Target.esp', true, false, 250);
});

it('Quick Auto Clean reports the passes that already ran when a later pass fails', async () => {
  let itmRuns = 0;
  const RemoveIdenticalToMaster = vi.fn(async (_p: string, apply: boolean) => {
    if (!apply) return 'DRY RUN: 3 identical-to-master record(s).';
    if (itmRuns++ === 1) throw new Error('disk full');
    return 'Removed 3 identical-to-master record(s) from A.esp.';
  });
  const CleanPlugin = vi.fn(async () => 'Cleaned A.esp: undeleted + disabled 2 record(s).');
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { RemoveIdenticalToMaster, CleanPlugin } } } });
  const result = renderActions();

  await act(async () => { await result.current.quickAutoClean(0); });

  const status = setStatus.mock.calls.at(-1)![0] as string;
  expect(status).toContain('Quick Auto Clean failed: disk full');
  expect(status).toContain('Pass 1: UDR: Cleaned A.esp: undeleted + disabled 2 record(s). | ITM: Removed 3 identical-to-master record(s) from A.esp.');
  expect(status).toContain('Pass 2: UDR: Cleaned A.esp: undeleted + disabled 2 record(s). | ITM: not run');
  expect(onReload).toHaveBeenCalled();
});

// Detects: the text export must send the trimmed folder with schema labels off and must not run after the prompt was cancelled.
it('exports the plugin to the trimmed folder without schema labels and skips a cancelled prompt', async () => {
  dialogs.prompt.mockResolvedValueOnce('  C:/Work/Text ').mockResolvedValueOnce(null);
  const result = renderActions();

  await act(async () => { await result.current.exportText(0); });
  expect(ExportPluginText).toHaveBeenCalledWith('Patch.esp', 'C:/Work/Text', false);
  expect(setStatus).toHaveBeenLastCalledWith('Exported Patch.esp.');

  await act(async () => { await result.current.exportText(0); });
  expect(ExportPluginText).toHaveBeenCalledTimes(1);
});

// Detects: the rebuild must pass overwrite false from the menu so it never replaces a plugin, and must accept only plugin file names.
it('rebuilds from the text folder with overwrite off and accepts only plugin file names', async () => {
  dialogs.prompt.mockResolvedValueOnce(' C:/Work/Text/Patch.esp.fo4txt ').mockResolvedValueOnce(' C:/Mods/Out.esp ');
  const result = renderActions();

  await act(async () => { await result.current.importText(); });
  expect(ImportPluginText).toHaveBeenCalledWith('C:/Work/Text/Patch.esp.fo4txt', 'C:/Mods/Out.esp', false);

  const { validate } = dialogs.prompt.mock.calls[1][0];
  expect(validate('C:/Mods/Out.esp')).toBeNull();
  expect(validate('C:/Mods/Out.ESM')).toBeNull();
  expect(validate('C:/Mods/Out.txt')).not.toBeNull();
  expect(validate('')).not.toBeNull();
});

it('reports a failed rebuild instead of throwing', async () => {
  ImportPluginText.mockRejectedValueOnce(new Error('Output file exists'));
  dialogs.prompt.mockResolvedValueOnce('C:/Text').mockResolvedValueOnce('C:/Out.esp');
  const result = renderActions();

  await act(async () => { await result.current.importText(); });
  expect(setStatus).toHaveBeenLastCalledWith(expect.stringContaining('Rebuild from text failed: '));
});

const authoringRow = (Field: string, Values: string[]) => ({ Field, DisplayLabel: Field, Values } as ConflictFieldRow);
const richMatrix: ConflictMatrix = {
  ...matrix,
  Rows: [
    authoringRow('Authoring\\EDID', ['TestList']),
    authoringRow('Authoring\\ICON[0]', ['a.dds']),
    authoringRow('Authoring\\ICON[1]', ['b.dds']),
    authoringRow('Authoring\\DESC', ['']),
    authoringRow('LVLI\\Chance', ['5']),
  ],
};

it('copies every present subrecord except EDID to the other selected records after one confirmation', async () => {
  const result = renderHook(() => useRecordActions({
    matrix: richMatrix, editablePlugins: [], closeMenu, setStatus, onReload, selected: [source, other], setErrorStr,
  })).result;

  await act(async () => { await result.current.copyAllToSelected(0); });

  expect(dialogs.confirm).toHaveBeenCalledTimes(1);
  expect((CopyElementToSelected.mock.calls as unknown[][]).map(c => c[2])).toEqual(['Authoring\\ICON[0]', 'Authoring\\ICON[1]']);
  expect(CopyElementToSelected).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 'Authoring\\ICON[0]', JSON.stringify([other]));
  expect(setStatus).toHaveBeenLastCalledWith('2 subrecord copies written across 1 selected record(s).');
});

it('copy multiple keeps the written copies, lists the failures and reloads when a later call fails', async () => {
  CopyElementToSelected
    .mockResolvedValueOnce(JSON.stringify({ applied: 2, skipped: [], failures: [] }))
    .mockRejectedValueOnce(new Error('disk full'));
  const third: BulkTarget = { plugin: 'Third.esp', formKey: '000802:Third.esp' };
  const result = renderHook(() => useRecordActions({
    matrix: richMatrix, editablePlugins: [], closeMenu, setStatus, onReload, selected: [source, other, third], setErrorStr,
  })).result;

  await act(async () => { await result.current.copyAllToSelected(0); });

  expect(CopyElementToSelected).toHaveBeenCalledTimes(2);
  expect(setStatus).toHaveBeenLastCalledWith('2 subrecord copies written across 2 selected record(s). 1 failed -- see the error list.');
  expect(setErrorStr).toHaveBeenCalledWith('1 subrecord copy could not be made:\nAuthoring\\ICON[1]: disk full');
  expect(onReload).toHaveBeenCalledTimes(1);
});

it('copy multiple names per-target refusals and skips the reload when nothing was written', async () => {
  CopyElementToSelected.mockRejectedValueOnce(new Error('bridge down'))
    .mockResolvedValueOnce(JSON.stringify({ applied: 0, skipped: [], failures: [{ plugin: 'Other.esp', formKey: '000801:Other.esp', reason: 'ElementNotAuthorable' }] }));
  const result = renderHook(() => useRecordActions({
    matrix: richMatrix, editablePlugins: [], closeMenu, setStatus, onReload, selected: [source, other], setErrorStr,
  })).result;
  await act(async () => { await result.current.copyAllToSelected(0); });
  expect(setStatus).toHaveBeenLastCalledWith('0 subrecord copies written across 1 selected record(s). 2 failed -- see the error list.');
  expect(setErrorStr.mock.calls[0][0]).toContain('Authoring\\ICON[1] -> Other.esp 000801:Other.esp: ElementNotAuthorable');
  expect(onReload).not.toHaveBeenCalled();
});

it('does not copy multiple when cancelled or when no other record is selected', async () => {
  dialogs.confirm.mockResolvedValue(false);
  const cancelled = renderHook(() => useRecordActions({
    matrix: richMatrix, editablePlugins: [], closeMenu, setStatus, onReload, selected: [source, other], setErrorStr,
  })).result;
  await act(async () => { await cancelled.current.copyAllToSelected(0); });
  const alone = renderHook(() => useRecordActions({
    matrix: richMatrix, editablePlugins: [], closeMenu, setStatus, onReload, selected: [source], setErrorStr,
  })).result;
  await act(async () => { await alone.current.copyAllToSelected(0); });
  expect(CopyElementToSelected).not.toHaveBeenCalled();
});

it('copies one subrecord into another plugin column of the same record', async () => {
  const result = renderActions();

  await act(async () => { await result.current.copyElementToPlugin(0, 0, subrecordRow); });

  expect(CopyElementToSelected).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 'Authoring\\ICON[0]',
    JSON.stringify([{ plugin: 'Patch.esp', formKey: '000800:Patch.esp' }]));
  expect(onReload).toHaveBeenCalledTimes(1);
});
