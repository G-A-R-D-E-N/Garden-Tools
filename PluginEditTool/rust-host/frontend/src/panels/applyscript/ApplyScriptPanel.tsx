import { useEffect, useState } from 'react';
import { FlaskConical, X } from 'lucide-react';
import { getBackend, getScript } from '../../core/backend';
import { errorText } from '../../core/errors';
import '../papyrus/PapyrusPanel.css';
import './ApplyScriptPanel.css';
import type { WorkerLike } from './applyScriptRunner';
import JsScriptMain, { type PluginInfo } from './JsScriptMain';
import LuaScriptMain from './LuaScriptMain';

export default function ApplyScriptPanel({ onClose, createWorker }: {
  onClose: () => void;
  createWorker?: (code: string) => WorkerLike;
}) {
  const backend = getBackend();
  const bridge = getScript();
  const scriptHost = typeof bridge?.Start === 'function' ? bridge : undefined;
  const [mode, setMode] = useState<'lua' | 'js'>('lua');
  const [plugins, setPlugins] = useState<PluginInfo[]>([]);
  const [error, setError] = useState('');

  useEffect(() => {
    if (!backend) return;
    let cancelled = false;
    void (async () => {
      try {
        const raw = JSON.parse(await backend.GetActivePlugins()) as Array<{ Name?: unknown; Editable?: unknown }>;
        const list = raw
          .filter(p => typeof p?.Name === 'string' && p.Name.length > 0)
          .map(p => ({ name: p.Name as string, editable: p.Editable === true }));
        if (!cancelled) setPlugins(list);
      } catch (e) {
        if (!cancelled) setError('Could not list plugins: ' + errorText(e));
      }
    })();
    return () => { cancelled = true; };
  }, [backend]);

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel applyscript-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><FlaskConical size={16} /> Apply Script</span>
          <div className="applyscript-tabs" role="tablist" aria-label="Script language">
            <button role="tab" className="applyscript-tab" aria-selected={mode === 'lua'} onClick={() => setMode('lua')}>Lua</button>
            <button role="tab" className="applyscript-tab" aria-selected={mode === 'js'} onClick={() => setMode('js')}>JavaScript</button>
          </div>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>
        {!backend && <div className="papyrus-warn">Backend bridge not available -- run the desktop app (not the browser dev server).</div>}
        {error && <div className="papyrus-warn" role="alert">{error}</div>}
        {bridge && !scriptHost && <div className="papyrus-warn">Running scripts is not available in this host yet.</div>}
        <LuaScriptMain host={scriptHost} plugins={plugins} onError={setError} hidden={mode !== 'lua'} />
        <JsScriptMain plugins={plugins} onError={setError} createWorker={createWorker} hidden={mode !== 'js'} />
      </div>
    </div>
  );
}
