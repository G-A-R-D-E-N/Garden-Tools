import { useId, useState } from 'react';
import { FolderOpen } from 'lucide-react';
import type { ArchiveHost, ImageColourReport, ImageToolsHost } from '../../core/backend';
import { useImageTask, useStored } from './imageToolsHooks';
import { Check, ErrorBanner, PathRow } from './ImageFields';
import ArchiveRow from './ArchiveRow';
import { IMAGE_DIALOG_FILTER, integerIn } from './imageToolsModel';

function Report({ report }: { report: ImageColourReport }) {
  return (
    <>
      <div className="archive-meta">
        {report.files.toLocaleString()} image(s), {report.pixels.toLocaleString()} pixels, {report.unique_colours.toLocaleString()} unique colours,{' '}
        {report.transparent_pixels.toLocaleString()} fully transparent, {report.translucent_pixels.toLocaleString()} partly transparent
      </div>
      <div className="archive-meta">
        Average <span className="image-tools-swatch" style={{ background: report.average }} /> {report.average}
      </div>
      {report.failed.map(failure => (
        <div key={failure.path} className="archive-meta image-tools-failure">{failure.path}: {failure.error}</div>
      ))}
      <table className="archive-table">
        <thead>
          <tr><th>Colour</th><th>Pixels</th><th>Share</th></tr>
        </thead>
        <tbody>
          {report.top.map(entry => (
            <tr key={entry.colour}>
              <td><span className="image-tools-swatch" style={{ background: entry.colour }} /> {entry.colour}</td>
              <td>{entry.pixels.toLocaleString()}</td>
              <td>{entry.percent.toFixed(2)}%</td>
            </tr>
          ))}
        </tbody>
      </table>
    </>
  );
}

export default function ColourReportTab({ host, files }: { host?: ImageToolsHost; files?: ArchiveHost }) {
  const [path, setPath] = useStored('report.path');
  const [archive, setArchive] = useStored('report.archive');
  const [top, setTop] = useStored('report.top', '32');
  const [recurse, setRecurse] = useState(true);
  const { busy, error, result, run } = useImageTask<ImageColourReport>();

  const entriesId = useId();
  const fromArchive = archive.trim() !== '';
  const count = integerIn(top, 1, 1024);
  const canRun = !busy && !!host?.ColourReport && (fromArchive || path.trim() !== '') && count !== undefined;

  const report = () => {
    if (!host?.ColourReport || !canRun) return;
    void run(() => host.ColourReport({
      path: path.trim(), ...(fromArchive ? { archive: archive.trim() } : {}), recurse, top: count,
    }));
  };

  const browseFile = async () => {
    const picked = await files?.BrowseForFile('Select a DDS or PNG image', IMAGE_DIALOG_FILTER);
    if (picked) setPath(picked);
  };
  const browseFolder = async () => {
    const picked = await files?.BrowseForFolder('Select a folder of images');
    if (picked) setPath(picked);
  };

  return (
    <>
      <ArchiveRow host={host} files={files} archive={archive} onArchive={setArchive} entriesId={entriesId} />
      <PathRow label="Image or folder" value={path} onChange={setPath} list={entriesId}
        placeholder={fromArchive ? 'Entry or folder inside the archive (blank is all of it)…' : 'Image, or folder of images…'}>
        {!fromArchive && (
          <>
            <button className="sidebar-action-btn" onClick={browseFile}>File…</button>
            <button className="sidebar-action-btn" onClick={browseFolder}><FolderOpen size={13} /> Folder…</button>
          </>
        )}
      </PathRow>
      <div className="archive-toolbar">
        <label>Colours listed{' '}
          <input className="image-tools-number" value={top} onChange={e => setTop(e.target.value)} inputMode="numeric" />
        </label>
        <Check label="Include subfolders" checked={recurse} onChange={setRecurse} />
        <button className="papyrus-run" onClick={report} disabled={!canRun}>{busy ? 'Counting…' : 'Count colours'}</button>
      </div>
      <div className="archive-body">
        <ErrorBanner error={error} />
        {result && <Report report={result} />}
      </div>
    </>
  );
}
