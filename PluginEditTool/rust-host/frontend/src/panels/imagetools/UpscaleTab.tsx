import { useId, useState } from 'react';
import { FolderOpen } from 'lucide-react';
import type { ArchiveHost, ImageBatchResult, ImageToolsHost } from '../../core/backend';
import { useImageTask, useStored } from './imageToolsHooks';
import { Check, ErrorBanner, PathRow } from './ImageFields';
import ArchiveRow from './ArchiveRow';
import BatchSummary from './BatchSummary';
import { IMAGE_DIALOG_FILTER, integerIn, MAX_SCALE } from './imageToolsModel';

export default function UpscaleTab({ host, files }: { host?: ImageToolsHost; files?: ArchiveHost }) {
  const [input, setInput] = useStored('upscale.input');
  const [archive, setArchive] = useStored('upscale.archive');
  const [outputFolder, setOutputFolder] = useStored('upscale.outputFolder');
  const [model, setModel] = useStored('upscale.model');
  const [scale, setScale] = useStored('upscale.scale', '2');
  const [recurse, setRecurse] = useState(true);
  const [overwrite, setOverwrite] = useState(false);
  const { busy, error, result, run } = useImageTask<ImageBatchResult>();
  const entriesId = useId();

  const fromArchive = archive.trim() !== '';
  const factor = integerIn(scale, 1, MAX_SCALE);
  const canRun = !busy && !!host?.Upscale && (fromArchive || input.trim() !== '') && factor !== undefined;

  const upscale = () => {
    if (!host?.Upscale || !canRun || factor === undefined) return;
    void run(() => host.Upscale({
      input: input.trim(),
      ...(fromArchive ? { archive: archive.trim() } : {}),
      output_folder: outputFolder.trim(),
      model: model.trim(),
      scale: factor,
      recurse,
      overwrite,
    }));
  };

  const browseFile = async () => {
    const picked = await files?.BrowseForFile('Select a DDS or PNG image', IMAGE_DIALOG_FILTER);
    if (picked) setInput(picked);
  };
  const browseFolder = async (title: string, apply: (path: string) => void) => {
    const picked = await files?.BrowseForFolder(title);
    if (picked) apply(picked);
  };

  return (
    <>
      <ArchiveRow host={host} files={files} archive={archive} onArchive={setArchive} entriesId={entriesId} />
      <PathRow label="Image or folder to upscale" value={input} onChange={setInput} list={entriesId}
        placeholder={fromArchive ? 'Entry or folder inside the archive (blank is all of it)…' : 'Image, or folder of images…'}>
        {!fromArchive && (
          <>
            <button className="sidebar-action-btn" onClick={browseFile}>File…</button>
            <button className="sidebar-action-btn" onClick={() => browseFolder('Select a folder of images', setInput)}>
              <FolderOpen size={13} /> Folder…
            </button>
          </>
        )}
      </PathRow>
      <PathRow label="Upscaled output folder" value={outputFolder} onChange={setOutputFolder}
        placeholder="Output folder (blank uses the Output Folder setting)…">
        <button className="sidebar-action-btn" onClick={() => browseFolder('Select the output folder', setOutputFolder)}>Output…</button>
      </PathRow>
      <div className="archive-toolbar">
        <label>Model{' '}
          <input className="image-tools-list" value={model} onChange={e => setModel(e.target.value)} placeholder="program default" />
        </label>
        <label>Scale{' '}
          <input className="image-tools-number" value={scale} onChange={e => setScale(e.target.value)} inputMode="numeric" />
        </label>
        <Check label="Include subfolders" checked={recurse} onChange={setRecurse} />
        <Check label="Replace existing files" checked={overwrite} onChange={setOverwrite} />
        <button className="papyrus-run" onClick={upscale} disabled={!canRun}>{busy ? 'Upscaling…' : 'Upscale'}</button>
      </div>
      <div className="archive-meta">
        Uses the image upscaler set in Settings, run once per image with --input, --output, --model and --scale. No upscaler is included.
      </div>
      <div className="archive-body">
        <ErrorBanner error={error} />
        {result && <BatchSummary result={result} />}
      </div>
    </>
  );
}
