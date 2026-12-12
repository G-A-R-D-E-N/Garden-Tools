import { useState } from 'react';
import { CheckCircle2, ChevronDown, ChevronRight, FileOutput, XCircle } from 'lucide-react';
import type { ArchiveHost } from '../../core/backend';
import { errorText } from '../../core/errors';
import { useDialogs } from '../../core/useDialogs';

interface Diagnostic { code: string; entryPath: string; message: string; isError: boolean }
interface RewriteReply {
  error?: string; exists?: boolean; output?: string; type?: string; fromVersion?: number; version?: number;
  entries?: number; bytes?: number; diagnostics?: Diagnostic[];
}

const VERSIONS = [
  { value: 1, label: 'Version 1 (original game)' },
  { value: 8, label: 'Version 8 (next-gen)' },
];

export default function ArchiveRewrite({ archive, archivePath, disabled }: { archive: ArchiveHost; archivePath: string; disabled: boolean }) {
  const { confirm } = useDialogs();
  const [open, setOpen] = useState(false);
  const [version, setVersion] = useState(1);
  const [busy, setBusy] = useState(false);
  const [reply, setReply] = useState<RewriteReply | null>(null);

  const run = async () => {
    if (!archive.RewriteVersion || busy) return;
    const out = await archive.BrowseForSave('Save the rewritten archive as', 'Bethesda archive (*.ba2)|*.ba2|All files|*.*');
    if (!out) return;
    setBusy(true); setReply(null);
    try {
      let parsed = JSON.parse(await archive.RewriteVersion(archivePath, out, version, false)) as RewriteReply;
      if (parsed.exists) {
        const replace = await confirm({ title: 'Replace existing archive?', message: `${out} already exists. Overwrite it with the rewritten archive?`, confirmLabel: 'Overwrite', danger: true });
        if (!replace) return;
        parsed = JSON.parse(await archive.RewriteVersion(archivePath, out, version, true)) as RewriteReply;
      }
      setReply(parsed);
    } catch (e) {
      setReply({ error: errorText(e) });
    } finally { setBusy(false); }
  };

  const ok = reply !== null && !reply.error;
  return (
    <div className="archive-compare-section">
      <button className="archive-compare-toggle" onClick={() => setOpen(o => !o)}>
        {open ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
        <FileOutput size={13} /> Save as version…
      </button>
      {open && (
        <div className="archive-compare-body">
          <div className="archive-compare-row">
            <span className="archive-compare-path">{archivePath || '(pick an archive above first)'}</span>
          </div>
          <div className="archive-compare-row">
            <select className="archive-filter-mode" value={version} onChange={e => setVersion(Number(e.target.value))} aria-label="Target archive version">
              {VERSIONS.map(v => <option key={v.value} value={v.value}>{v.label}</option>)}
            </select>
            <button className="papyrus-run" onClick={run} disabled={busy || disabled || !archivePath || !archive.RewriteVersion}>
              {busy ? 'Writing…' : 'Save as…'}
            </button>
          </div>
          <span className="archive-preview-note">Writes a new file. The source archive and the game's Data folder are never changed in place.</span>
          {reply && (
            <div className={`papyrus-banner ${ok ? 'ok' : 'error'}`}>
              {ok ? <CheckCircle2 size={15} /> : <XCircle size={15} />}
              <span className="papyrus-banner-text">
                {ok
                  ? `Wrote ${reply.entries} ${reply.type} entr${reply.entries === 1 ? 'y' : 'ies'} as version ${reply.version} (was ${reply.fromVersion}) to ${reply.output}`
                  : reply.error?.replace(/^Error: /, '')}
              </span>
            </div>
          )}
          {ok && (reply.diagnostics?.length ?? 0) > 0 && (
            <ul className="archive-diagnostics" aria-label="Validation diagnostics">
              {reply.diagnostics!.map((d, i) => (
                <li key={`${d.code}:${d.entryPath}:${i}`}><strong>{d.code}</strong>{d.entryPath ? ` (${d.entryPath})` : ''}: {d.message}</li>
              ))}
            </ul>
          )}
        </div>
      )}
    </div>
  );
}
