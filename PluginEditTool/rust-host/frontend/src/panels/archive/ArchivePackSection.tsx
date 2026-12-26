import { useEffect, useState } from 'react';
import { CheckCircle2, ChevronDown, ChevronRight, Package as PackageIcon, XCircle } from 'lucide-react';
import type { ArchiveHost, ArchivePackOptions } from '../../core/backend';
import { errorText } from '../../core/errors';
import { useDialogs } from '../../core/useDialogs';
import { packReplyText, withOverwriteConfirm } from './archiveReplies';
import { PackOptionsFields } from './packOptions';
import { readLS, setLS } from './useArchiveListing';

function usePackForm(archive: ArchiveHost | undefined, options: ArchivePackOptions) {
  const { confirm } = useDialogs();
  const [sources, setSources] = useState<string[]>(() => {
    try { return JSON.parse(readLS('packSources', '[]')); } catch { return []; }
  });
  const [output, setOutput] = useState(() => readLS('packOutput', ''));
  const [format, setFormat] = useState(() => readLS('packFormat', 'General'));
  const [root, setRoot] = useState(() => readLS('packRoot', ''));
  const [busy, setBusy] = useState(false);
  const [result, setResult] = useState('');

  useEffect(() => setLS('packSources', JSON.stringify(sources)), [sources]);
  useEffect(() => setLS('packOutput', output), [output]);
  useEffect(() => setLS('packFormat', format), [format]);
  useEffect(() => setLS('packRoot', root), [root]);

  const addSource = async () => {
    if (!archive) return;
    const p = await archive.BrowseForFolder('Add a source folder to pack');
    if (p && !sources.includes(p)) setSources(prev => [...prev, p]);
  };
  const removeSource = (p: string) => setSources(prev => prev.filter(x => x !== p));
  const browseOutput = async () => {
    if (!archive) return;
    const p = await archive.BrowseForSave('Save the new .ba2 as', 'Bethesda archive (*.ba2)|*.ba2|All files|*.*');
    if (p) setOutput(p);
  };
  const browseRoot = async () => {
    if (!archive) return;
    const p = await archive.BrowseForFolder('Select the root folder (in-archive paths are computed relative to this)');
    if (p) setRoot(p);
  };
  const incomplete = sources.length === 0 || !output.trim() || !root.trim();
  const run = async () => {
    if (!archive || incomplete) return;
    setBusy(true); setResult('');
    try {
      const sourcesJson = JSON.stringify(sources);
      const optionsJson = JSON.stringify(options);
      const compress = options.compression !== 'none';
      const res = await withOverwriteConfirm(
        overwrite => archive.Pack(sourcesJson, output, format, root, compress, false, overwrite, optionsJson),
        () => confirm({
          title: 'Replace existing archive?',
          message: `${output} already exists. Overwrite it with the new archive?`,
          confirmLabel: 'Overwrite',
          danger: true,
        }),
      );
      if (res !== null) setResult(packReplyText(res, output));
    } catch (e) {
      setResult('Error: ' + errorText(e));
    } finally { setBusy(false); }
  };

  return {
    sources, output, setOutput, format, setFormat, root, setRoot, busy, result, incomplete,
    addSource, removeSource, browseOutput, browseRoot, run,
  };
}

export default function ArchivePackSection({ archive, options, onOptionsChange }: {
  archive: ArchiveHost | undefined; options: ArchivePackOptions; onOptionsChange: (next: ArchivePackOptions) => void;
}) {
  const [open, setOpen] = useState(false);
  const form = usePackForm(archive, options);
  const { sources, busy, result } = form;
  const succeeded = /^(RESULT: success|Packed )/.test(result);
  const unavailable = !archive;
  return (
    <div className="archive-compare-section">
      <button className="archive-compare-toggle" onClick={() => setOpen(o => !o)}>
        {open ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
        <PackageIcon size={13} /> Pack folder(s) into a new BA2
      </button>
      {open && (
        <div className="archive-compare-body">
          <div className="archive-compare-row">
            <span className="archive-compare-label">Src:</span>
            <button className="sidebar-action-btn" onClick={form.addSource} disabled={unavailable}>Add folder…</button>
            <span className="archive-compare-path">{sources.length === 0 ? '(none added yet)' : `${sources.length} folder(s)`}</span>
          </div>
          {sources.map(p => (
            <div key={p} className="archive-compare-row">
              <span className="archive-compare-label" />
              <span className="archive-compare-path">{p}</span>
              <button className="sidebar-action-btn" onClick={() => form.removeSource(p)}>Remove</button>
            </div>
          ))}
          <div className="archive-compare-row">
            <span className="archive-compare-label">Out:</span>
            <input className="archive-path-input" value={form.output} onChange={e => form.setOutput(e.target.value)} placeholder="Output .ba2 path…" />
            <button className="sidebar-action-btn" onClick={form.browseOutput} disabled={unavailable}>Save…</button>
          </div>
          <div className="archive-compare-row">
            <span className="archive-compare-label">Root:</span>
            <input className="archive-path-input" value={form.root} onChange={e => form.setRoot(e.target.value)} placeholder="Folder each source's in-archive path is relative to (e.g. the mod's Data\ folder)…" />
            <button className="sidebar-action-btn" onClick={form.browseRoot} disabled={unavailable}>Browse…</button>
          </div>
          <div className="archive-compare-row">
            <span className="archive-compare-label">Fmt:</span>
            <select className="archive-filter-mode" value={form.format} onChange={e => form.setFormat(e.target.value)}>
              <option value="General">General (sounds/meshes/scripts/...)</option>
              <option value="DDS">DDS (textures only)</option>
            </select>
          </div>
          <div className="archive-compare-row">
            <PackOptionsFields value={options} onChange={onOptionsChange} disabled={busy} />
            <button className="papyrus-run" onClick={form.run} disabled={busy || unavailable || form.incomplete}>
              {busy ? 'Packing…' : 'Pack'}
            </button>
          </div>

          {result && (
            <div className={`papyrus-banner ${succeeded ? 'ok' : 'error'}`}>
              {succeeded ? <CheckCircle2 size={15} /> : <XCircle size={15} />}
              <span className="papyrus-banner-text">{result.split('\n')[0]}</span>
            </div>
          )}
        </div>
      )}
    </div>
  );
}
