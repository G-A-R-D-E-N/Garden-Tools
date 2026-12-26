import { FolderGit2, FolderOpen } from 'lucide-react';
import { getModProject } from '../../core/backend';
import type { ModProjectHost } from '../../core/hosts/modProject';
import { GitSection, NewProjectSection, PipelineSection, ReportSection, SourceSection } from './ModProjectSections';
import { useModProjectSession } from './useModProjectSession';
import './ModProjectPanel.css';

function ModProjectWorkspace({ host, onClose }: { host: ModProjectHost; onClose: () => void }) {
  const session = useModProjectSession(host);
  const { busy, folder, problem, status, report } = session;
  return (
    <div className="modproject-panel">
      <header className="modproject-header">
        <FolderGit2 size={18} />
        <h2>Mod Project</h2>
        <input aria-label="Mod folder" className="modproject-folder" value={folder} placeholder="Mod folder" disabled={busy}
          onChange={event => session.changeFolder(event.target.value)} />
        <button type="button" disabled={busy || !folder} onClick={() => session.open(folder)}>Open</button>
        <button type="button" disabled={busy} onClick={session.browse}><FolderOpen size={14} /> Browse</button>
        <button type="button" onClick={onClose}>Close</button>
      </header>
      {problem && <div className="modproject-error" role="alert">{problem}</div>}
      {status && <div role="status">{status}</div>}
      <NewProjectSection session={session} />
      <SourceSection session={session} />
      <PipelineSection session={session} />
      {report && <ReportSection report={report} />}
      <GitSection session={session} />
    </div>
  );
}

export default function ModProjectPanel({ onClose }: { onClose: () => void }) {
  const host = getModProject();
  if (!host) {
    return (
      <div className="modproject-panel">
        <div className="modproject-error">Mod project bridge not available. Restart FO4IDE.</div>
        <button type="button" onClick={onClose}>Close</button>
      </div>
    );
  }
  return <ModProjectWorkspace host={host} onClose={onClose} />;
}
