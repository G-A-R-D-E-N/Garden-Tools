import { useEffect, useMemo } from 'react';
import {
  ArrowDownUp, Download, Eraser, FilePlus2, FolderOpen, ListFilter, PencilLine, Plus, Power, Save, Star,
} from 'lucide-react';
import type { ConflictMatrix } from '../core/backend';
import { useRecordActions } from '../panels/record/recordActions';
import { usePluginActions } from '../panels/plugin/pluginActions';
import { useActiveFile } from '../core/activeFile';
import { keepInViewport } from '../core/overlay';

export interface PluginMenuTarget { x: number; y: number; plugin: string }

const stubMatrix = (plugin: string): ConflictMatrix => ({
  FormKey: '', EditorID: '', Type: '', Winner: plugin, Plugins: [plugin], Rows: [], Level: '',
});

function useDismiss(onClose: () => void) {
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => { if (e.key === 'Escape') onClose(); };
    window.addEventListener('click', onClose);
    window.addEventListener('contextmenu', onClose, true);
    window.addEventListener('keydown', onKey);
    return () => {
      window.removeEventListener('click', onClose);
      window.removeEventListener('contextmenu', onClose, true);
      window.removeEventListener('keydown', onKey);
    };
  }, [onClose]);
}

export function FileMenu({ x, y, onClose, setStatus, onPluginsChanged }: {
  x: number; y: number;
  onClose: () => void;
  setStatus: (status: string) => void;
  onPluginsChanged: () => void;
}) {
  const plugins = usePluginActions({ setStatus, onPluginsChanged });
  useDismiss(onClose);
  return (
    <div className="rv-context" role="menu" ref={keepInViewport} style={{ left: x, top: y }}>
      <button type="button" role="menuitem" onClick={() => { onClose(); void plugins.newPlugin(); }}>
        <FilePlus2 size={13} /> New plugin…
      </button>
      <button type="button" role="menuitem" onClick={() => { onClose(); void plugins.loadAdditionalPlugin(); }}>
        <FolderOpen size={13} /> Load additional plugin…
      </button>
    </div>
  );
}

export default function PluginContextMenu({ menu, onClose, setStatus, onReload, onPluginsChanged, onPluginClosed, onExport }: {
  menu: PluginMenuTarget;
  onClose: () => void;
  setStatus: (status: string) => void;
  onReload: () => Promise<void>;
  onPluginsChanged: () => void;
  onPluginClosed?: (plugin: string) => void;
  onExport: (plugin: string) => void;
}) {
  const matrix = useMemo(() => stubMatrix(menu.plugin), [menu.plugin]);
  const records = useRecordActions({
    matrix, editablePlugins: [menu.plugin], closeMenu: onClose, setStatus, onReload, onPluginsChanged,
  });
  const plugins = usePluginActions({ setStatus, onPluginsChanged, onPluginClosed });
  const isActive = (useActiveFile() ?? '').toLowerCase() === menu.plugin.toLowerCase();
  const { plugin } = menu;
  const run = (action: () => unknown) => () => { onClose(); void action(); };
  useDismiss(onClose);

  return (
    <div className="rv-context" role="menu" ref={keepInViewport} style={{ left: menu.x, top: menu.y }}>
      <div className="rv-context-label">Plugin: {plugin}</div>
      <button type="button" role="menuitem" onClick={run(plugins.newPlugin)}><FilePlus2 size={13} /> New plugin…</button>
      <button type="button" role="menuitem" onClick={run(plugins.loadAdditionalPlugin)}><FolderOpen size={13} /> Load additional plugin…</button>
      <button type="button" role="menuitem" onClick={run(() => plugins.toggleActiveFile(plugin))}>
        <Star size={13} /> {isActive ? 'Clear active file' : 'Set as active file'}
      </button>
      <div className="rv-context-sep" />
      <button type="button" role="menuitem" onClick={() => records.addMasters(0)}><Plus size={13} /> Add masters…</button>
      <button type="button" role="menuitem" onClick={() => records.cleanMasters(0)}><Eraser size={13} /> Clean masters</button>
      <button type="button" role="menuitem" onClick={run(() => plugins.sortMasters(plugin))}><ArrowDownUp size={13} /> Sort masters</button>
      <div className="rv-context-sep" />
      <button type="button" role="menuitem" onClick={run(() => plugins.markModified(plugin))}><PencilLine size={13} /> Mark modified</button>
      <button type="button" role="menuitem" onClick={() => records.savePlugin(0)}><Save size={13} /> Save</button>
      <button type="button" role="menuitem" onClick={() => records.checkForErrors(0)}><ListFilter size={13} /> Check for errors</button>
      <button type="button" role="menuitem" onClick={() => records.quickAutoClean(0)}><Eraser size={13} /> Quick Auto Clean (UDR + ITM)…</button>
      <button type="button" role="menuitem" onClick={run(() => onExport(plugin))}><Download size={13} /> Export plugin…</button>
      <div className="rv-context-sep" />
      <button type="button" role="menuitem" className="rv-danger" onClick={run(() => plugins.closePlugin(plugin))}
        title="Unload this plugin from the session; refused while other loaded plugins need it">
        <Power size={13} /> Close plugin
      </button>
    </div>
  );
}
