import { getArchive, getBackend, getMasters, type ActivePlugin, type MastersListResult } from '../../core/backend';
import { useDialogs } from '../../core/useDialogs';
import { errorText } from '../../core/errors';
import { getActiveFile, setActiveFile } from '../../core/activeFile';
import { loadOrderNames, sortMastersByLoadOrder } from './mastersSort';
import { listAfterWrites, trackWrite } from './useMastersLoad';

export const PLUGIN_SUFFIXES = ['.esp', '.esl', '.esm'];

const protectedNames = new Set([
  'fallout4.esm', 'dlcrobot.esm', 'dlccoast.esm', 'dlcworkshop01.esm', 'dlcworkshop02.esm',
  'dlcworkshop03.esm', 'dlcnukaworld.esm', 'dlcultrahighresolution.esm',
]);
const reservedStems = new Set(['con', 'prn', 'aux', 'nul']);

export function validateNewPluginName(fileName: string, loaded: readonly string[]): string | null {
  const name = fileName.trim();
  const lower = name.toLowerCase();
  const dot = lower.indexOf('.');
  const stem = dot < 0 ? lower : lower.slice(0, dot);
  if (PLUGIN_SUFFIXES.includes(lower) || name === '') return 'Enter a plugin name.';
  if (name.endsWith('.')) return 'A plugin filename cannot end with a dot.';
  if ([...name].some(ch => ch < ' ' || '<>:"/\\|?*'.includes(ch))) {
    return 'A plugin filename cannot contain < > : " / \\ | ? * or control characters.';
  }
  if (reservedStems.has(stem) || /^(com|lpt)[1-9]$/.test(stem)) return 'That name is a reserved Windows device name.';
  if (protectedNames.has(lower) || (lower.startsWith('cc') && PLUGIN_SUFFIXES.some(s => lower.endsWith(s)))) {
    return 'That name belongs to a game or Creation Club plugin.';
  }
  if (loaded.some(n => n.toLowerCase() === lower)) return `${name} is already loaded.`;
  return null;
}

async function loadedPlugins(): Promise<ActivePlugin[]> {
  const b = getBackend();
  return b ? JSON.parse(await b.GetActivePlugins()) as ActivePlugin[] : [];
}

interface PluginActionOptions {
  setStatus: (status: string) => void;
  onPluginsChanged?: () => void;
  onPluginClosed?: (plugin: string) => void;
}

function useOpenActions({ setStatus, onPluginsChanged }: PluginActionOptions) {
  const { prompt: askPrompt } = useDialogs();

  const newPlugin = async () => {
    const b = getBackend();
    if (!b) { setStatus('New plugin needs the desktop app: the plugin backend is not available.'); return; }
    let loaded: string[] = [];
    try { loaded = (await loadedPlugins()).map(p => p.Name); } catch { loaded = []; }
    const name = await askPrompt({
      title: 'New plugin', label: 'Plugin name', placeholder: 'MyMod', confirmLabel: 'Create',
      description: 'Creates an empty plugin and adds it to this session. Choose .esl for a light plugin and .esm for a master.',
      suffixes: PLUGIN_SUFFIXES,
      validate: v => validateNewPluginName(v, loaded),
    });
    if (!name) return;
    setStatus(`Creating ${name}…`);
    try { setStatus(await b.CreatePlugin(name)); onPluginsChanged?.(); }
    catch (e) { setStatus('Create plugin failed: ' + errorText(e)); }
  };

  const loadAdditionalPlugin = async () => {
    const b = getBackend();
    if (!b) { setStatus('Loading a plugin needs the desktop app: the plugin backend is not available.'); return; }
    const picker = getArchive();
    const path = picker
      ? await picker.BrowseForFile('Load additional plugin', 'Plugin (*.esp;*.esm;*.esl)|*.esp;*.esm;*.esl|All files|*.*')
      : await askPrompt({
        title: 'Load additional plugin', label: 'Path to the .esp/.esm/.esl', placeholder: 'C:\\Mods\\MyMod.esp',
        confirmLabel: 'Load', validate: v => v.trim().length > 0 ? null : 'Enter a file path.',
      });
    if (!path?.trim()) return;
    setStatus('Loading plugin…');
    try {
      const reply = JSON.parse(await b.OpenPlugin(path.trim())) as { plugin?: string };
      setStatus(`Loaded ${reply.plugin ?? path.trim()}.`);
      onPluginsChanged?.();
    } catch (e) { setStatus('Load plugin failed: ' + errorText(e)); }
  };

  return { newPlugin, loadAdditionalPlugin };
}

export function usePluginActions(options: PluginActionOptions) {
  const { setStatus, onPluginsChanged, onPluginClosed } = options;
  const { confirm: askConfirm } = useDialogs();
  const open = useOpenActions(options);

  const markModified = async (plugin: string) => {
    const b = getBackend();
    if (!b) return;
    try { await b.MarkModified(plugin); setStatus(`Marked ${plugin} modified.`); onPluginsChanged?.(); }
    catch (e) { setStatus('Mark modified failed: ' + errorText(e)); }
  };

  const closePlugin = async (plugin: string) => {
    const b = getBackend();
    if (!b) return;
    try {
      const row = (await loadedPlugins()).find(p => p.Name.toLowerCase() === plugin.toLowerCase());
      const pending = !!row?.Pending;
      if (pending && !await askConfirm({
        title: 'Close plugin', danger: true, confirmLabel: 'Discard and close',
        message: `${plugin} has unsaved changes. Close it and discard them? The plugin file is not written. Script and string table files written since the last save are put back or removed.`,
      })) return;
      await b.ClosePlugin(plugin, pending);
      if ((getActiveFile() ?? '').toLowerCase() === plugin.toLowerCase()) setActiveFile(null);
      onPluginClosed?.(plugin);
      const listed = (await loadedPlugins().catch(() => []))
        .some(p => p.Name.toLowerCase() === plugin.toLowerCase());
      setStatus(listed
        ? `${plugin} is part of the load order, so it stays listed. It has no open edit session now.`
        : `Closed ${plugin}.`);
      onPluginsChanged?.();
    } catch (e) { setStatus('Close plugin failed: ' + errorText(e)); }
  };

  const sortMasters = async (plugin: string) => {
    const b = getBackend();
    const masters = getMasters();
    if (!b || !masters) return;
    try {
      const parsed = JSON.parse(await listAfterWrites(masters, plugin)) as MastersListResult;
      if (parsed.error) throw new Error(parsed.error);
      const order = (parsed.masters ?? []).map(m => m.name);
      const sorted = sortMastersByLoadOrder(order, loadOrderNames(await b.GetActivePlugins()));
      if (sorted.every((name, i) => name === order[i])) { setStatus(`Masters of ${plugin} already match the load order.`); return; }
      setStatus(await trackWrite(plugin, masters.Reorder(plugin, JSON.stringify(sorted))));
      onPluginsChanged?.();
    } catch (e) { setStatus('Sort masters failed: ' + errorText(e)); }
  };

  const toggleActiveFile = (plugin: string) => {
    const clear = (getActiveFile() ?? '').toLowerCase() === plugin.toLowerCase();
    setActiveFile(clear ? null : plugin);
    setStatus(clear ? 'Active file cleared.' : `${plugin} is the active file; target pickers preselect it.`);
  };

  return { ...open, markModified, closePlugin, sortMasters, toggleActiveFile };
}
