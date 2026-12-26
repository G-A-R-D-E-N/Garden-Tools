import { useId, useState } from 'react';
import { FolderOpen } from 'lucide-react';
import type { ArchiveHost, ImageBatchResult, ImageToolsHost } from '../../core/backend';
import { useImageTask, useStored } from './imageToolsHooks';
import { Check, ConvertFields, ErrorBanner, PathRow } from './ImageFields';
import ArchiveRow from './ArchiveRow';
import BatchSummary from './BatchSummary';
import { blankOrIntegerIn, convertOptions, DEFAULT_CONVERT, parseList, parseSizes } from './imageToolsModel';

export default function BatchResizeTab({ host, files }: { host?: ImageToolsHost; files?: ArchiveHost }) {
  const [folder, setFolder] = useStored('batch.folder');
  const [archive, setArchive] = useStored('batch.archive');
  const [outputFolder, setOutputFolder] = useStored('batch.outputFolder');
  const [sizes, setSizes] = useStored('batch.sizes', '1024');
  const [ignore, setIgnore] = useStored('batch.ignore');
  const [options, setOptions] = useState(DEFAULT_CONVERT);
  const [recurse, setRecurse] = useState(true);
  const [perSize, setPerSize] = useState(false);
  const [overwrite, setOverwrite] = useState(false);
  const { busy, error, result, run } = useImageTask<ImageBatchResult>();
  const entriesId = useId();
  const fromArchive = archive.trim() !== '';

  const parsedSizes = parseSizes(sizes);
  const canRun = !busy && !!host?.BatchResize && (fromArchive || folder.trim() !== '') && parsedSizes !== null
    && blankOrIntegerIn(options.colours, 2, 256);

  const resize = () => {
    if (!host?.BatchResize || !canRun || !parsedSizes) return;
    void run(() => host.BatchResize({
      folder: folder.trim(),
      ...(fromArchive ? { archive: archive.trim() } : {}),
      output_folder: outputFolder.trim(),
      sizes: parsedSizes,
      ignore: parseList(ignore),
      recurse,
      per_size_folders: perSize,
      overwrite,
      ...convertOptions(options),
    }));
  };

  const browse = async (title: string, apply: (path: string) => void) => {
    const path = await files?.BrowseForFolder(title);
    if (path) apply(path);
  };

  return (
    <>
      <ArchiveRow host={host} files={files} archive={archive} onArchive={setArchive} entriesId={entriesId} />
      <PathRow label="Source folder" value={folder} onChange={setFolder} list={entriesId}
        placeholder={fromArchive ? 'Folder inside the archive (blank is all of it)…' : 'Folder of .dds or .png images…'}>
        {!fromArchive && (
          <button className="sidebar-action-btn" onClick={() => browse('Select a folder of images', setFolder)}>
            <FolderOpen size={13} /> Folder…
          </button>
        )}
      </PathRow>
      <PathRow label="Output folder" value={outputFolder} onChange={setOutputFolder}
        placeholder="Output folder (blank uses the Output Folder setting)…">
        <button className="sidebar-action-btn" onClick={() => browse('Select the output folder', setOutputFolder)}>Output…</button>
      </PathRow>
      <div className="archive-toolbar">
        <label>Sizes{' '}
          <input className="image-tools-list" value={sizes} onChange={e => setSizes(e.target.value)}
            title="Longest side of each copy, comma separated (up to 8)" />
        </label>
        <label>Skip names containing{' '}
          <input className="image-tools-list" value={ignore} onChange={e => setIgnore(e.target.value)} placeholder="_n, _s" />
        </label>
        <Check label="Include subfolders" checked={recurse} onChange={setRecurse} />
        <Check label="One folder per size" checked={perSize} onChange={setPerSize} />
        <Check label="Replace existing files" checked={overwrite} onChange={setOverwrite} />
        <button className="papyrus-run" onClick={resize} disabled={!canRun}>{busy ? 'Resizing…' : 'Resize folder'}</button>
      </div>
      <ConvertFields values={options} onChange={setOptions} />
      <div className="archive-body">
        <ErrorBanner error={error} />
        {result && <BatchSummary result={result} />}
      </div>
    </>
  );
}
