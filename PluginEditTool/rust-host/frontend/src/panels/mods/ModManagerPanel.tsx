import { useState } from 'react';
import { getMods } from '../../core/backend';
import type { ModsHost } from '../../core/hosts/mods';
import { DeployBar, InstallForm, ModList, PluginList, ProfileBar } from './ModListSections';
import { ArchlistForm, CkJobs, MassPack } from './ModToolsSections';
import { browseFolder, useModSession } from './useModSession';
import './ModManagerPanel.css';

function ModWorkspace({ host, onClose }: { host: ModsHost; onClose: () => void }) {
  const session = useModSession(host);
  const { instanceInput, setInstanceInput, state, problem, notice, busy, open, create } = session;
  const [gamePath, setGamePath] = useState('');
  return (
    <div className="mods-panel">
      <header className="mods-row">
        <h2>Mod Manager</h2>
        <input aria-label="Instance folder" className="mods-grow" placeholder="Instance folder" value={instanceInput}
          onChange={event => setInstanceInput(event.target.value)} />
        <button type="button" onClick={() => browseFolder(setInstanceInput)}>Browse…</button>
        <button type="button" disabled={busy || !instanceInput.trim()} onClick={() => void open()}>Open</button>
        <button type="button" onClick={onClose}>Close</button>
      </header>
      <div className="mods-row">
        <input aria-label="Game folder for a new instance" className="mods-grow"
          placeholder="Game folder for a new instance (empty uses Settings)" value={gamePath}
          onChange={event => setGamePath(event.target.value)} />
        <button type="button" disabled={busy || !instanceInput.trim()} onClick={() => void create(gamePath)}>
          Create instance
        </button>
      </div>
      {problem && <div className="mods-error" role="alert">{problem}</div>}
      {notice && (
        <div role="status">
          <div>{notice.text}</div>
          {notice.warnings.map(warning => <div key={warning} className="mods-warning">{warning}</div>)}
        </div>
      )}
      {state && (
        <>
          <ProfileBar session={session} state={state} />
          <DeployBar session={session} state={state} />
          <div className="mods-columns">
            <ModList session={session} state={state} />
            <PluginList session={session} state={state} />
          </div>
          <InstallForm session={session} />
          <MassPack key={state.instanceDir} session={session} instanceDir={state.instanceDir} />
        </>
      )}
      <ArchlistForm session={session} />
      <CkJobs host={host} />
    </div>
  );
}

export default function ModManagerPanel({ onClose }: { onClose: () => void }) {
  const host = getMods();
  if (!host) {
    return (
      <div className="mods-panel">
        <div className="mods-warning">Mod manager bridge not available. Restart FO4IDE.</div>
        <button type="button" onClick={onClose}>Close</button>
      </div>
    );
  }
  return <ModWorkspace host={host} onClose={onClose} />;
}
