import { act, renderHook } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import { PLUGIN_SUFFIXES, usePluginActions, validateNewPluginName } from './pluginActions';
import { listAfterWrites, trackWrite } from './useMastersLoad';
import { withSuffix } from '../../core/useDialogs';
import { getActiveFile, setActiveFile } from '../../core/activeFile';
import { getMasters } from '../../core/backend';

const dialogs = vi.hoisted(() => ({ prompt: vi.fn(), confirm: vi.fn() }));
vi.mock('../../core/useDialogs', async importOriginal => ({
  ...await importOriginal<typeof import('../../core/useDialogs')>(),
  useDialogs: () => ({ confirm: dialogs.confirm, prompt: dialogs.prompt }),
}));

const GetActivePlugins = vi.fn();
const CreatePlugin = vi.fn();
const OpenPlugin = vi.fn();
const MarkModified = vi.fn();
const ClosePlugin = vi.fn();
const List = vi.fn();
const Reorder = vi.fn();
const BrowseForFile = vi.fn();
const setStatus = vi.fn();
const onPluginsChanged = vi.fn();

const renderActions = () => renderHook(() => usePluginActions({ setStatus, onPluginsChanged })).result;
const settle = () => new Promise(resolve => setTimeout(resolve, 0));

beforeEach(() => {
  GetActivePlugins.mockResolvedValue(JSON.stringify([
    { Name: 'Fallout4.esm', LoadOrder: 0 }, { Name: 'Base.esp', LoadOrder: 1 }, { Name: 'Dirty.esp', LoadOrder: 2, Pending: true },
  ]));
  CreatePlugin.mockResolvedValue('Created new plugin.');
  OpenPlugin.mockResolvedValue(JSON.stringify({ ok: true, plugin: 'Extra.esp' }));
  MarkModified.mockResolvedValue('{}');
  ClosePlugin.mockResolvedValue('{}');
  vi.stubGlobal('chrome', { webview: { hostObjects: {
    backend: { GetActivePlugins, CreatePlugin, OpenPlugin, MarkModified, ClosePlugin },
    masters: { List, Reorder },
    archive: { BrowseForFile },
  } } });
});

afterEach(() => {
  vi.unstubAllGlobals();
  vi.resetAllMocks();
});

it('validates new plugin names the way the host does', () => {
  const loaded = ['Fallout4.esm', 'Base.esp'];
  expect(validateNewPluginName('MyMod.esp', loaded)).toBeNull();
  expect(validateNewPluginName('.esp', loaded)).toContain('Enter a plugin name');
  expect(validateNewPluginName('bad:name.esp', loaded)).toContain('cannot contain');
  expect(validateNewPluginName('trailing..', loaded)).toContain('dot');
  expect(validateNewPluginName('CON.esp', loaded)).toContain('reserved');
  expect(validateNewPluginName('lpt1.esl', loaded)).toContain('reserved');
  expect(validateNewPluginName('Fallout4.esm', ['x'])).toContain('game or Creation Club');
  expect(validateNewPluginName('ccFoo.esp', loaded)).toContain('game or Creation Club');
  expect(validateNewPluginName('base.ESP', loaded)).toContain('already loaded');
});

it('adds the chosen extension unless one is typed', () => {
  expect(withSuffix('MyMod', '.esl', PLUGIN_SUFFIXES)).toBe('MyMod.esl');
  expect(withSuffix(' Typed.ESM ', '.esp', PLUGIN_SUFFIXES)).toBe('Typed.ESM');
});

it('New plugin prompts with the extension choice and creates the plugin in the session', async () => {
  dialogs.prompt.mockResolvedValue('MyMod.esl');
  const result = renderActions();

  await act(async () => { await result.current.newPlugin(); });

  const request = dialogs.prompt.mock.calls[0][0];
  expect(request.suffixes).toEqual(['.esp', '.esl', '.esm']);
  expect(request.validate('Base.esp')).toContain('already loaded');
  expect(CreatePlugin).toHaveBeenCalledWith('MyMod.esl');
  expect(onPluginsChanged).toHaveBeenCalled();
});

it('New plugin does nothing when cancelled and shows the host error when creation fails', async () => {
  dialogs.prompt.mockResolvedValueOnce(null);
  const result = renderActions();
  await act(async () => { await result.current.newPlugin(); });
  expect(CreatePlugin).not.toHaveBeenCalled();

  dialogs.prompt.mockResolvedValueOnce('A.esp');
  CreatePlugin.mockRejectedValueOnce(new Error('No trusted new plugin folder is configured.'));
  await act(async () => { await result.current.newPlugin(); });
  expect(setStatus).toHaveBeenLastCalledWith('Create plugin failed: No trusted new plugin folder is configured.');
  expect(onPluginsChanged).not.toHaveBeenCalled();
});

it('Load additional plugin opens the browsed path and falls back to a prompt without the picker', async () => {
  BrowseForFile.mockResolvedValue('C:\\Mods\\Extra.esp');
  const result = renderActions();
  await act(async () => { await result.current.loadAdditionalPlugin(); });
  expect(OpenPlugin).toHaveBeenCalledWith('C:\\Mods\\Extra.esp');
  expect(setStatus).toHaveBeenLastCalledWith('Loaded Extra.esp.');
  expect(onPluginsChanged).toHaveBeenCalledTimes(1);

  BrowseForFile.mockResolvedValue('');
  await act(async () => { await result.current.loadAdditionalPlugin(); });
  expect(OpenPlugin).toHaveBeenCalledTimes(1);

  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { OpenPlugin, GetActivePlugins } } } });
  dialogs.prompt.mockResolvedValue(' D:\\X.esm ');
  const noPicker = renderActions();
  await act(async () => { await noPicker.current.loadAdditionalPlugin(); });
  expect(OpenPlugin).toHaveBeenLastCalledWith('D:\\X.esm');
});

it('Mark modified calls the host for the plugin', async () => {
  const result = renderActions();
  await act(async () => { await result.current.markModified('Base.esp'); });
  expect(MarkModified).toHaveBeenCalledWith('Base.esp');
  expect(setStatus).toHaveBeenLastCalledWith('Marked Base.esp modified.');
});

it('Close plugin closes a clean plugin without asking', async () => {
  const result = renderActions();
  await act(async () => { await result.current.closePlugin('Base.esp'); });
  expect(dialogs.confirm).not.toHaveBeenCalled();
  expect(ClosePlugin).toHaveBeenCalledWith('Base.esp', false);
  expect(onPluginsChanged).toHaveBeenCalled();
});

it('Close plugin clears the active file and reports the closed plugin, but only after the host accepts', async () => {
  const onPluginClosed = vi.fn();
  const result = renderHook(() => usePluginActions({ setStatus, onPluginsChanged, onPluginClosed })).result;
  setActiveFile('Base.esp');
  await act(async () => { await result.current.closePlugin('base.esp'); });
  expect(getActiveFile()).toBeNull();
  expect(onPluginClosed).toHaveBeenCalledWith('base.esp');

  setActiveFile('Other.esp');
  await act(async () => { await result.current.closePlugin('Base.esp'); });
  expect(getActiveFile()).toBe('Other.esp');

  ClosePlugin.mockRejectedValue(new Error('PluginHasDependents'));
  onPluginClosed.mockClear();
  setActiveFile('Base.esp');
  await act(async () => { await result.current.closePlugin('Base.esp'); });
  expect(getActiveFile()).toBe('Base.esp');
  expect(onPluginClosed).not.toHaveBeenCalled();
  setActiveFile(null);
});

it('Close plugin asks before discarding pending edits and passes the discard flag only when confirmed', async () => {
  dialogs.confirm.mockResolvedValueOnce(false);
  const result = renderActions();
  await act(async () => { await result.current.closePlugin('Dirty.esp'); });
  expect(ClosePlugin).not.toHaveBeenCalled();

  dialogs.confirm.mockResolvedValueOnce(true);
  await act(async () => { await result.current.closePlugin('dirty.esp'); });
  expect(ClosePlugin).toHaveBeenCalledWith('dirty.esp', true);
});

it('Close plugin says when the plugin stays in the load order', async () => {
  const result = renderActions();
  await act(async () => { await result.current.closePlugin('Base.esp'); });
  expect(setStatus).toHaveBeenLastCalledWith('Base.esp is part of the load order, so it stays listed. It has no open edit session now.');
});

it('Close plugin shows the host refusal when other plugins depend on it and does not refresh', async () => {
  ClosePlugin.mockRejectedValueOnce(new Error('Cannot close Base.esp: these loaded plugins list it as a master: Child.esp'));
  const result = renderActions();
  await act(async () => { await result.current.closePlugin('Base.esp'); });
  expect(setStatus).toHaveBeenLastCalledWith('Close plugin failed: Cannot close Base.esp: these loaded plugins list it as a master: Child.esp');
  expect(onPluginsChanged).not.toHaveBeenCalled();
});

it('Sort masters reorders by the load order and writes nothing when already sorted', async () => {
  List.mockResolvedValue(JSON.stringify({ masters: [{ name: 'Base.esp' }, { name: 'Fallout4.esm' }] }));
  Reorder.mockResolvedValue('Wrote 2 masters.');
  const result = renderActions();
  await act(async () => { await result.current.sortMasters('Dirty.esp'); });
  expect(Reorder).toHaveBeenCalledWith('Dirty.esp', JSON.stringify(['Fallout4.esm', 'Base.esp']));
  expect(onPluginsChanged).toHaveBeenCalled();

  List.mockResolvedValue(JSON.stringify({ masters: [{ name: 'Fallout4.esm' }, { name: 'Base.esp' }] }));
  await act(async () => { await result.current.sortMasters('Dirty.esp'); });
  expect(Reorder).toHaveBeenCalledTimes(1);
  expect(setStatus).toHaveBeenLastCalledWith('Masters of Dirty.esp already match the load order.');
});

it('Sort masters waits for a pending write on the plugin before listing its masters', async () => {
  let finishWrite!: (reply: string) => void;
  void trackWrite('Dirty.esp', new Promise<string>(resolve => { finishWrite = resolve; }));
  List.mockResolvedValue(JSON.stringify({ masters: [{ name: 'Base.esp' }, { name: 'Fallout4.esm' }] }));
  Reorder.mockResolvedValue('Wrote 2 masters.');
  const result = renderActions();
  const sorting = result.current.sortMasters('Dirty.esp');
  await settle();
  expect(List).not.toHaveBeenCalled();
  finishWrite('Cleaned Dirty.esp.');
  await sorting;
  expect(List).toHaveBeenCalledWith('Dirty.esp');
  expect(Reorder).toHaveBeenCalledWith('Dirty.esp', JSON.stringify(['Fallout4.esm', 'Base.esp']));
});

it('listAfterWrites also waits for a write registered while it waits on an earlier one', async () => {
  let finishFirst!: (reply: string) => void;
  let finishSecond!: (reply: string) => void;
  void trackWrite('Dirty.esp', new Promise<string>(resolve => { finishFirst = resolve; }));
  const listing = listAfterWrites(getMasters()!, 'Dirty.esp');
  void trackWrite('Dirty.esp', new Promise<string>(resolve => { finishSecond = resolve; }));
  List.mockResolvedValue(JSON.stringify({ masters: [{ name: 'Base.esp' }] }));
  finishFirst('First write done.');
  await settle();
  expect(List).not.toHaveBeenCalled();
  finishSecond('Second write done.');
  expect(JSON.parse(await listing)).toEqual({ masters: [{ name: 'Base.esp' }] });
  expect(List).toHaveBeenCalledTimes(1);
});
