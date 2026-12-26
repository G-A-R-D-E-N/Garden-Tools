import { FolderOpen, Package } from 'lucide-react';
import { getFomod } from '../../core/backend';
import type { FomodFinding, FomodHost } from '../../core/hosts/fomod';
import FomodEditor from './FomodEditor';
import FomodTree from './FomodTree';
import { type Sel, fomodEdits, selectionFromPath } from './fomodModel';
import { type FomodSession, useFomodSession } from './useFomodSession';
import './FomodPanel.css';

function FomodHeader({ session, onClose }: { session: FomodSession; onClose: () => void }) {
  const { busy, folderInput, setFolderInput, open, browse } = session;
  return (
    <header className="fomod-header">
      <Package size={18} />
      <h2>FOMOD Builder</h2>
      <input aria-label="Mod folder" className="fomod-folder" value={folderInput} placeholder="Mod folder"
        onChange={event => setFolderInput(event.target.value)} />
      <button type="button" disabled={busy || !folderInput} onClick={() => open(folderInput)}>Open</button>
      <button type="button" disabled={busy} onClick={browse}><FolderOpen size={14} /> Browse</button>
      <button type="button" onClick={onClose}>Close</button>
    </header>
  );
}

function FomodFindings({ findings, onSelect }: { findings: FomodFinding[]; onSelect: (sel: Sel) => void }) {
  return (
    <section className="fomod-findings" aria-label="Validation">
      <h4>Validation</h4>
      {findings.length === 0
        ? <div className="fomod-muted">No findings. Run Validate to check the installer.</div>
        : (
          <ul>
            {findings.map((finding, i) => (
              <li key={i} className={`fomod-finding fomod-${finding.severity}`}>
                <button type="button" onClick={() => onSelect(selectionFromPath(finding.path))}>
                  <strong>{finding.severity}</strong> {finding.message}
                </button>
                <code>{finding.path}</code>
              </li>
            ))}
          </ul>
        )}
    </section>
  );
}

function FomodDocumentView({ session, host }: { session: FomodSession; host: FomodHost }) {
  const { doc, busy, readErrors, sel, setSel, folder, xml, findings } = session;
  if (!doc) return null;
  const config = doc.module ?? null;
  const edits = fomodEdits(session.edit);
  return (
    <>
      <div className="fomod-actions">
        <button type="button" disabled={busy} onClick={session.validate}>Validate</button>
        <button type="button" disabled={busy} onClick={session.preview}>Preview XML</button>
        <button type="button" disabled={busy} onClick={session.save}>Save</button>
        {readErrors.length > 0 && (
          <button type="button" disabled={busy} onClick={session.startNew}>Start new config</button>
        )}
      </div>
      <div className="fomod-body">
        {config && <FomodTree config={config} sel={sel} setSel={setSel} edits={edits} />}
        <div className="fomod-editor">
          {config && <FomodEditor doc={doc} config={config} sel={sel} edits={edits} host={host} folder={folder} />}
        </div>
      </div>
      {xml && (
        <div className="fomod-xml">
          <h4>info.xml</h4>
          <pre aria-label="info.xml preview">{xml.info}</pre>
          <h4>ModuleConfig.xml</h4>
          <pre aria-label="ModuleConfig.xml preview">{xml.module}</pre>
        </div>
      )}
      <FomodFindings findings={findings} onSelect={setSel} />
    </>
  );
}

function FomodWorkspace({ host, onClose }: { host: FomodHost; onClose: () => void }) {
  const session = useFomodSession(host);
  const { problem, status, dirty, notes } = session;
  return (
    <div className="fomod-panel">
      <FomodHeader session={session} onClose={onClose} />
      {problem && <div className="fomod-error" role="alert">{problem}</div>}
      {status && <div className="fomod-status">{status}{dirty ? ' (unsaved changes)' : ''}</div>}
      {notes.map(note => <div className="fomod-muted" key={note}>{note}</div>)}
      <FomodDocumentView session={session} host={host} />
    </div>
  );
}

export default function FomodPanel({ onClose }: { onClose: () => void }) {
  const host = getFomod();
  if (!host) {
    return (
      <div className="fomod-panel">
        <div className="fomod-warning">FOMOD bridge not available. Restart FO4IDE.</div>
        <button type="button" onClick={onClose}>Close</button>
      </div>
    );
  }
  return <FomodWorkspace host={host} onClose={onClose} />;
}
