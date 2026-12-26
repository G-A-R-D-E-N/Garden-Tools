import { useState } from 'react';
import { CheckCircle2, ChevronDown, ChevronRight, Files, FilePen, Info, XCircle } from 'lucide-react';
import type { ArchiveEditInput, ArchiveHost, ArchiveIdenticalResult, ArchiveInfoResult, ArchivePackOptions } from '../../core/backend';
import { errorText } from '../../core/errors';
import { useDialogs } from '../../core/useDialogs';
import { packReplyText, parseArchiveReply, withOverwriteConfirm } from './archiveReplies';
import { PackOptionsFields } from './packOptions';
import { ARCHIVE_INFO_NO_FLAGS } from './packOptionsModel';

const bytesText = (n: number | undefined) => `${(n ?? 0).toLocaleString()} B`;

interface Props {
  archive: ArchiveHost;
  archivePath: string;
  selected: string[];
  options: ArchivePackOptions;
  onOptionsChange: (next: ArchivePackOptions) => void;
}

function Section({ open, onToggle, icon, title, children }: {
  open: boolean; onToggle: () => void; icon: React.ReactNode; title: string; children: React.ReactNode;
}) {
  return (
    <div className="archive-compare-section">
      <button className="archive-compare-toggle" onClick={onToggle}>
        {open ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
        {icon} {title}
      </button>
      {open && <div className="archive-compare-body">{children}</div>}
    </div>
  );
}

export function ArchiveInfoSection({ archive, archivePath }: Pick<Props, 'archive' | 'archivePath'>) {
  const [open, setOpen] = useState(false);
  const [busy, setBusy] = useState(false);
  const [info, setInfo] = useState<{ path: string; result: ArchiveInfoResult } | null>(null);
  const [error, setError] = useState('');
  const path = archivePath.trim();
  const run = async () => {
    if (!archive.Info || !path) return;
    setBusy(true); setError(''); setInfo(null);
    try {
      const parsed = parseArchiveReply<ArchiveInfoResult>(await archive.Info(path));
      if (parsed.error) throw new Error(parsed.error);
      setInfo({ path, result: parsed });
    } catch (e) { setError('Could not read archive info: ' + errorText(e)); } finally { setBusy(false); }
  };
  return (
    <Section open={open} onToggle={() => setOpen(o => !o)} icon={<Info size={13} />} title="Archive info">
      <div className="archive-meta">Reads the archive header: type, version, how many data chunks are compressed or stored and how much data is shared between files.</div>
      <div className="archive-compare-row">
        <span className="archive-compare-path">{path || '(pick an archive above first)'}</span>
        <button className="papyrus-run" onClick={run} disabled={busy || !archive.Info || !path}>{busy ? 'Reading…' : 'Show info'}</button>
      </div>
      {!archive.Info && <div className="nif-view-empty">This build of the desktop app has no archive info.</div>}
      {error && <div className="nif-view-empty">{error}</div>}
      {info && <ArchiveInfoTable result={info.result} stale={info.path !== path} />}
    </Section>
  );
}

function ArchiveInfoTable({ result: r, stale }: { result: ArchiveInfoResult; stale: boolean }) {
  const flags = r.flags && r.flags.length > 0 ? r.flags.join(', ') : ARCHIVE_INFO_NO_FLAGS;
  return (
    <table className="archive-table">
      <tbody>
        {stale && <tr><td colSpan={2}>These details are for a different path. Show info again to refresh.</td></tr>}
        <tr><td>Type</td><td>{r.typeLabel ?? r.type}</td></tr>
        <tr><td>Version</td><td>{r.version}</td></tr>
        <tr><td>Flags</td><td>{flags}</td></tr>
        <tr><td>Names stored</td><td>{r.hasNameTable ? 'yes' : 'no'}</td></tr>
        <tr><td>File size</td><td>{bytesText(r.fileSize)}</td></tr>
        <tr><td>Files</td><td>{(r.entryCount ?? 0).toLocaleString()}</td></tr>
        <tr><td>Data chunks</td><td>{(r.chunkCount ?? 0).toLocaleString()} ({r.compressedChunks ?? 0} compressed, {r.storedChunks ?? 0} stored)</td></tr>
        <tr><td>Shared data</td><td>{r.sharedChunks ?? 0} chunk(s), {bytesText(r.sharedBytes)} not repeated</td></tr>
        <tr><td>Packed / unpacked</td><td>{bytesText(r.packedBytes)} / {bytesText(r.unpackedBytes)}</td></tr>
      </tbody>
    </table>
  );
}

export function ArchiveIdenticalSection({ archive, archivePath }: Pick<Props, 'archive' | 'archivePath'>) {
  const [open, setOpen] = useState(false);
  const [busy, setBusy] = useState(false);
  const [found, setFound] = useState<{ path: string; result: ArchiveIdenticalResult } | null>(null);
  const [error, setError] = useState('');
  const path = archivePath.trim();
  const run = async () => {
    if (!archive.FindIdentical || !path) return;
    setBusy(true); setError(''); setFound(null);
    try {
      const parsed = parseArchiveReply<ArchiveIdenticalResult>(await archive.FindIdentical(path));
      if (parsed.error) throw new Error(parsed.error);
      setFound({ path, result: parsed });
    } catch (e) { setError('Could not compare files: ' + errorText(e)); } finally { setBusy(false); }
  };
  const r = found?.result;
  return (
    <Section open={open} onToggle={() => setOpen(o => !o)} icon={<Files size={13} />} title="Find identical files">
      <div className="archive-meta">Lists files whose contents are byte for byte equal. Packing with shared data stores each group once.</div>
      <div className="archive-compare-row">
        <span className="archive-compare-path">{path || '(pick an archive above first)'}</span>
        <button className="papyrus-run" onClick={run} disabled={busy || !archive.FindIdentical || !path}>{busy ? 'Comparing…' : 'Find identical'}</button>
      </div>
      {!archive.FindIdentical && <div className="nif-view-empty">This build of the desktop app cannot search for identical files.</div>}
      {error && <div className="nif-view-empty">{error}</div>}
      {r && found && (
        <div className="archive-compare-results">
          {found.path !== path && <div className="nif-view-empty">These results are for a different path. Search again to refresh.</div>}
          <div className="archive-compare-summary">
            <span>{r.groupCount ?? 0} group(s) of identical files</span>
            <span>{r.duplicateFiles ?? 0} file(s) involved</span>
            <span>{bytesText(r.wastedBytes)} repeated</span>
          </div>
          {(r.groups ?? []).slice(0, 100).map(g => (
            <div key={g.paths[0]} className="archive-compare-list">
              <div className="archive-compare-list-head">{g.count} files, {bytesText(g.size)} each</div>
              {g.paths.map(p => <div key={p} className="archive-compare-list-row">{p}</div>)}
            </div>
          ))}
        </div>
      )}
    </Section>
  );
}

export function ArchiveEditSection({ archive, archivePath, selected, options, onOptionsChange }: Props) {
  const { confirm } = useDialogs();
  const [open, setOpen] = useState(false);
  const [edits, setEdits] = useState<ArchiveEditInput[]>([]);
  const [innerPath, setInnerPath] = useState('');
  const [sourceFile, setSourceFile] = useState('');
  const [output, setOutput] = useState('');
  const [busy, setBusy] = useState(false);
  const [result, setResult] = useState('');
  const path = archivePath.trim();
  const target = output.trim() || path;

  const [editsPath, setEditsPath] = useState(path);
  if (editsPath !== path) { setEditsPath(path); setEdits([]); setResult(''); }

  const upsert = (edit: ArchiveEditInput) => setEdits(prev => [...prev.filter(x => x.relativePath !== edit.relativePath), edit]);
  const browseSource = async () => {
    const p = await archive.BrowseForFile('Select the file to put in the archive', 'All files|*.*');
    if (p) setSourceFile(p);
  };
  const browseOutput = async () => {
    const p = await archive.BrowseForSave('Save the edited .ba2 as', 'Bethesda archive (*.ba2)|*.ba2|All files|*.*');
    if (p) setOutput(p);
  };
  const addFile = () => {
    if (!innerPath.trim() || !sourceFile.trim()) return;
    upsert({ relativePath: innerPath.trim(), sourcePath: sourceFile.trim() });
    setInnerPath(''); setSourceFile('');
  };
  const blocked = !archive.Edit || !path || edits.length === 0;
  const run = async () => {
    if (blocked) return;
    setBusy(true); setResult('');
    try {
      const editsJson = JSON.stringify(edits);
      const optionsJson = JSON.stringify(options);
      const res = await withOverwriteConfirm(
        overwrite => archive.Edit!(path, editsJson, target, optionsJson, false, overwrite),
        () => confirm({
          title: 'Replace existing archive?',
          message: `${target} already exists. Overwrite it with the edited archive?`,
          confirmLabel: 'Overwrite',
          danger: true,
        }),
      );
      if (res === null) return;
      const text = packReplyText(res, target, 'archive edit failed');
      setResult(text);
      if (/^Packed /.test(text)) setEdits([]);
    } catch (e) { setResult('Error: ' + errorText(e)); } finally { setBusy(false); }
  };
  const ok = /^Packed /.test(result);
  return (
    <Section open={open} onToggle={() => setOpen(o => !o)} icon={<FilePen size={13} />} title="Edit archive (replace, add or remove files)">
      <div className="archive-meta">Rebuilds the archive with your changes into the output below; files you do not touch keep their stored bytes. The pack choices apply to the rewritten archive.</div>
      {!archive.Edit && <div className="nif-view-empty">This build of the desktop app cannot edit archives.</div>}
      <div className="archive-compare-row">
        <span className="archive-compare-label">Add:</span>
        <input className="archive-path-input" value={innerPath} onChange={e => setInnerPath(e.target.value)}
               placeholder="In-archive path, e.g. Meshes\Gun.nif (replaces a file with the same path)…" />
      </div>
      <div className="archive-compare-row">
        <span className="archive-compare-label">File:</span>
        <input className="archive-path-input" value={sourceFile} onChange={e => setSourceFile(e.target.value)} placeholder="File on disk…" />
        <button className="sidebar-action-btn" onClick={browseSource}>Browse…</button>
        <button className="sidebar-action-btn" onClick={addFile} disabled={!innerPath.trim() || !sourceFile.trim()}>Replace / add</button>
      </div>
      <div className="archive-compare-row">
        <button className="sidebar-action-btn" disabled={selected.length === 0}
                onClick={() => selected.forEach(p => upsert({ relativePath: p, remove: true }))}>
          Remove selected ({selected.length})
        </button>
      </div>
      <EditList edits={edits} onUndo={relativePath => setEdits(prev => prev.filter(x => x.relativePath !== relativePath))} />
      <div className="archive-compare-row">
        <span className="archive-compare-label">Out:</span>
        <input className="archive-path-input" value={output} onChange={e => setOutput(e.target.value)} placeholder={path || 'Output .ba2 (empty replaces the open archive)…'} />
        <button className="sidebar-action-btn" onClick={browseOutput}>Save…</button>
      </div>
      <div className="archive-compare-row">
        <PackOptionsFields value={options} onChange={onOptionsChange} disabled={busy} />
        <button className="papyrus-run" onClick={run} disabled={busy || blocked}>{busy ? 'Writing…' : 'Apply edits'}</button>
      </div>
      {result && <EditResult ok={ok} text={result} />}
    </Section>
  );
}

function EditList({ edits, onUndo }: { edits: ArchiveEditInput[]; onUndo: (relativePath: string) => void }) {
  return edits.map(e => (
    <div key={e.relativePath} className="archive-compare-row">
      <span className="archive-compare-label">{e.remove ? 'Remove' : 'Set'}</span>
      <span className="archive-compare-path">{e.relativePath}{e.sourcePath ? ` <- ${e.sourcePath}` : ''}</span>
      <button className="sidebar-action-btn" onClick={() => onUndo(e.relativePath)}>Undo</button>
    </div>
  ));
}

function EditResult({ ok, text }: { ok: boolean; text: string }) {
  return (
    <div className={`papyrus-banner ${ok ? 'ok' : 'error'}`}>
      {ok ? <CheckCircle2 size={15} /> : <XCircle size={15} />}
      <span className="papyrus-banner-text">{text}</span>
    </div>
  );
}
