import { useState, useEffect, type ReactNode } from 'react';
import { Link2, X, RefreshCw } from 'lucide-react';
import { getMasters } from '../../core/backend';
import { MasterLog, MasterSections, ResultBanner } from './MasterSections';
import { useMasterLoader, useCleanMasters, useMasterOrder, useMasterSave, type MasterContext } from './useMasterActions';
import { useMasterFlags } from './useMasterFlags';
import { useMasterHeader } from './useMasterHeader';
import { useMasterStatus, useMastersSources } from './useMastersLoad';
import '../papyrus/PapyrusPanel.css';
import './MastersPanel.css';

const LS = (k: string, d: string) => localStorage.getItem('masters.' + k) ?? d;
const setLS = (k: string, v: string) => localStorage.setItem('masters.' + k, v);

interface Props {
  onClose?: () => void;
  initialPlugin?: string;
  embedded?: boolean;
}

interface FrameProps {
  embedded: boolean;
  activePlugin: string;
  onClose?: () => void;
  unavailable: boolean;
  children: ReactNode;
}

function MastersFrame({ embedded, activePlugin, onClose, unavailable, children }: FrameProps) {
  const panelBody = (
    <div className={embedded ? 'masters-embedded' : 'papyrus-modal glass-panel masters-modal'} onClick={e => e.stopPropagation()}>
      <div className="papyrus-header">
        <span className="papyrus-title"><Link2 size={16} /> {embedded ? `File Header — ${activePlugin}` : 'Masters'}</span>
        {onClose && <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>}
      </div>

      {unavailable && <div className="papyrus-warn">Masters bridge not available -- run the desktop app (not the browser dev server).</div>}

      {children}
    </div>
  );

  return embedded ? panelBody : <div className="papyrus-overlay" onClick={onClose}>{panelBody}</div>;
}

export default function MastersPanel({ onClose, initialPlugin, embedded = false }: Props) {
  const [plugin, setPlugin] = useState(() => initialPlugin || LS('plugin', ''));
  const activePlugin = embedded && initialPlugin ? initialPlugin : plugin;
  const header = useMasterHeader();
  const status = useMasterStatus();

  const masters = getMasters();
  const unavailable = !masters;

  useEffect(() => {
    if (!embedded) setLS('plugin', plugin);
  }, [embedded, plugin]);

  const { plugins, loadSeqRef } = useMastersSources({ masters, embedded, initialPlugin, header, status });
  const context: MasterContext = { masters, activePlugin, loadSeqRef, header, status };
  const load = useMasterLoader(context);
  const actions = {
    order: useMasterOrder(context, load),
    flags: useMasterFlags(context),
    writes: { cleanMasters: useCleanMasters(context, load), ...useMasterSave(context, load) },
  };
  const { busy, result, error } = status;

  const selectPlugin = (name: string) => {
    loadSeqRef.current++;
    setPlugin(name);
    header.clear();
    status.setResult('');
    status.setError('');
    status.setBusy(false);
  };

  return (
    <MastersFrame embedded={embedded} activePlugin={activePlugin} onClose={onClose} unavailable={unavailable}>
      {!embedded && (
        <div className="masters-toolbar">
          <select className="masters-plugin-select" value={plugin} onChange={e => selectPlugin(e.target.value)} disabled={unavailable}>
            <option value="">Choose a plugin…</option>
            {plugins.map(p => <option key={p} value={p}>{p}</option>)}
          </select>
          <button className="papyrus-run masters-load-btn" onClick={() => load()} disabled={busy || unavailable || !plugin.trim()}>
            <RefreshCw size={13} /> {busy ? 'Loading…' : 'Load'}
          </button>
        </div>
      )}

      <div className="masters-body">
        {!header.rows ? (
          <div className="nif-view-empty">{unavailable ? 'Masters bridge unavailable.' : error || 'Pick a plugin, then Load.'}</div>
        ) : (
          <MasterSections rows={header.rows} header={header} actions={actions} busy={busy} unavailable={unavailable} />
        )}

        <ResultBanner result={result} />

        <MasterLog log={status.log} onClear={status.clearLog} />
      </div>
    </MastersFrame>
  );
}
