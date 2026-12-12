import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import { DialogProvider } from '../core/dialogs';
import PluginContextMenu, { FileMenu } from './PluginContextMenu';

const GetActivePlugins = vi.fn();
const ClosePlugin = vi.fn();
const MarkModified = vi.fn();
const SavePlugin = vi.fn();
const setStatus = vi.fn();
const onPluginsChanged = vi.fn();
const onExport = vi.fn();
const onClose = vi.fn();
const onReload = vi.fn(async () => {});

beforeEach(() => {
  GetActivePlugins.mockResolvedValue(JSON.stringify([{ Name: 'Base.esp', LoadOrder: 0 }]));
  ClosePlugin.mockResolvedValue('{}');
  MarkModified.mockResolvedValue('{}');
  SavePlugin.mockResolvedValue('Saved Base.esp');
  vi.stubGlobal('chrome', { webview: { hostObjects: {
    backend: { GetActivePlugins, ClosePlugin, MarkModified, SavePlugin },
  } } });
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
  vi.resetAllMocks();
  onReload.mockResolvedValue(undefined);
});

const menu = () => render(
  <DialogProvider>
    <PluginContextMenu menu={{ x: 1, y: 2, plugin: 'Base.esp' }} onClose={onClose} setStatus={setStatus}
      onReload={onReload} onPluginsChanged={onPluginsChanged} onExport={onExport} />
  </DialogProvider>);

it('lists every plugin-level action', () => {
  menu();
  for (const name of [
    /New plugin/, /Add masters/, /Clean masters/, /Sort masters/, /Mark modified/, /^Save$/,
    /Close plugin/, /Load additional plugin/, /Set as active file/, /Check for errors/, /Quick Auto Clean/, /Export plugin/,
  ]) expect(screen.getByRole('menuitem', { name })).toBeTruthy();
});

it('Export, Mark modified, Save and Close act on the right-clicked plugin', async () => {
  menu();
  fireEvent.click(screen.getByRole('menuitem', { name: /Export plugin/ }));
  expect(onExport).toHaveBeenCalledWith('Base.esp');

  fireEvent.click(screen.getByRole('menuitem', { name: /Mark modified/ }));
  await waitFor(() => expect(MarkModified).toHaveBeenCalledWith('Base.esp'));

  fireEvent.click(screen.getByRole('menuitem', { name: /^Save$/ }));
  await waitFor(() => expect(SavePlugin).toHaveBeenCalledWith('Base.esp', ''));

  fireEvent.click(screen.getByRole('menuitem', { name: /Close plugin/ }));
  await waitFor(() => expect(ClosePlugin).toHaveBeenCalledWith('Base.esp', false));
});

it('reports the host refusal when closing a plugin others depend on', async () => {
  ClosePlugin.mockRejectedValue(new Error('Cannot close Base.esp: these loaded plugins list it as a master: Child.esp'));
  menu();
  fireEvent.click(screen.getByRole('menuitem', { name: /Close plugin/ }));
  await waitFor(() => expect(setStatus).toHaveBeenCalledWith(expect.stringContaining('Child.esp')));
  expect(onPluginsChanged).not.toHaveBeenCalled();
});

it('closes on Escape', () => {
  menu();
  fireEvent.keyDown(window, { key: 'Escape' });
  expect(onClose).toHaveBeenCalled();
});

it('File menu offers New plugin and Load additional plugin', () => {
  render(<DialogProvider><FileMenu x={0} y={0} onClose={onClose} setStatus={setStatus} onPluginsChanged={onPluginsChanged} /></DialogProvider>);
  expect(screen.getByRole('menuitem', { name: /New plugin/ })).toBeTruthy();
  expect(screen.getByRole('menuitem', { name: /Load additional plugin/ })).toBeTruthy();
});

it('Set as active file stores the plugin and the item flips to Clear', async () => {
  localStorage.clear();
  menu();
  fireEvent.click(screen.getByRole('menuitem', { name: /Set as active file/ }));
  expect(localStorage.getItem('fo4ide.activeFile')).toBe('Base.esp');
  expect(setStatus).toHaveBeenCalledWith(expect.stringContaining('Base.esp is the active file'));
  cleanup();
  menu();
  fireEvent.click(screen.getByRole('menuitem', { name: /Clear active file/ }));
  expect(localStorage.getItem('fo4ide.activeFile')).toBeNull();
  localStorage.clear();
});
