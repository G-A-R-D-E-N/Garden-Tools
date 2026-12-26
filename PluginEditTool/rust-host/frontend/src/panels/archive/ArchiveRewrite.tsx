import { useState } from 'react';
import { CheckCircle2, ChevronDown, ChevronRight, FileOutput, XCircle } from 'lucide-react';
import type { ArchiveHost } from '../../core/backend';
import { errorText } from '../../core/errors';
import { useDialogs } from '../../core/useDialogs';
import { withOverwriteConfirm } from './archiveReplies';

interface Diagnostic { code: string; entryPath: string; message: string; isError: boolean }
interface RewriteReply {
  error?: string; exists?: boolean; output?: string; type?: string; fromVersion?: number; version?: number;
  entries?: number; bytes?: number; diagnostics?: Diagnostic[];
  outputPath?: string; toVersion?: number; entryCount?: number;
}

const VERSIONS = [
  { value: 1, label: 'Version 1 (original game)' },
  { value: 8, label: 'Version 8 (next-gen)' },
];

const hostReply = (reply: RewriteReply): RewriteReply => ({
  ...reply,
  output: reply.output ?? reply.outputPath,
  version: reply.version ?? reply.toVersion,
  entries: reply.entries ?? reply.entryCount,
});

function wroteText(reply: RewriteReply): string {
  const kind = reply.type ? `${reply.type} ` : '';
  const noun = reply.entries === 1 ? 'entry' : 'entries';
  return `Wrote ${reply.entries} ${kind}${noun} as version ${reply.version} (was ${reply.fromVersion}) to ${reply.output}`;
}

function RewriteResult({ reply }: { reply: RewriteReply }) {
  const ok = !reply.error;
  return (
    <>
      <div className={`papyrus-banner ${ok ? 'ok' : 'error'}`}>
        {ok ? <CheckCircle2 size={15} /> : <XCircle size={15} />}
        <span className="papyrus-banner-text">
          {ok ? wroteText(reply) : reply.error?.replace(/^Error: /, '')}
        </span>
      </div>
      {ok && (reply.diagnostics?.length ?? 0) > 0 && (
        <ul className="archive-diagnostics" aria-label="Validation diagnostics">
          {reply.diagnostics!.map((d, i) => (
            <li key={`${d.code}:${d.entryPath}:${i}`}><strong>{d.code}</strong>{d.entryPath ? ` (${d.entryPath})` : ''}: {d.message}</li>
          ))}
        </ul>
      )}
    </>
  );
}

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
      const parsed = await withOverwriteConfirm(
        async overwrite => {
          const next = JSON.parse(await archive.RewriteVersion!(archivePath, out, version, overwrite)) as RewriteReply;
          return next.exists && !overwrite ? 'EXISTS:' : next;
        },
        () => confirm({ title: 'Replace existing archive?', message: `${out} already exists. Overwrite it with the rewritten archive?`, confirmLabel: 'Overwrite', danger: true }),
      );
      if (parsed !== null) setReply(hostReply(parsed as RewriteReply));
    } catch (e) {
      setReply({ error: errorText(e) });
    } finally { setBusy(false); }
  };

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
          {reply && <RewriteResult reply={reply} />}
        </div>
      )}
    </div>
  );
}
