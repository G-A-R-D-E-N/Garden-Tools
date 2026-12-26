import { useId, useState } from 'react';
import { FolderOpen } from 'lucide-react';
import type { ArchiveHost, ImageProcessRequest, ImageProcessResult, ImageToolsHost } from '../../core/backend';
import { useImageTask, useStored } from './imageToolsHooks';
import { Check, ConvertFields, ErrorBanner, PathRow } from './ImageFields';
import ArchiveRow from './ArchiveRow';
import {
  blankOrIntegerIn, convertOptions, DEFAULT_CONVERT, DDS_DIALOG_FILTER, IMAGE_DIALOG_FILTER, integerIn, MAX_SIDE,
} from './imageToolsModel';

function ResizeResult({ result }: { result: ImageProcessResult }) {
  const before = `${result.source_width}x${result.source_height} ${result.source_format}`;
  if (result.skipped) {
    return <div className="archive-meta">Nothing written: {before} would have been enlarged to {result.width}x{result.height}.</div>;
  }
  return (
    <>
      <div className="archive-meta">
        {before} to {result.width}x{result.height} {result.format}, {result.mips} mip level(s), {(result.bytes ?? 0).toLocaleString()} bytes
      </div>
      <div className="archive-meta">Written to {result.outputPath}</div>
      {result.colours_after !== undefined && (
        <div className="archive-meta">
          Colours: {(result.colours_before ?? 0).toLocaleString()} to {result.colours_after.toLocaleString()}
        </div>
      )}
      {result.warnings.map(warning => <div key={warning} className="papyrus-banner warn">{warning}</div>)}
    </>
  );
}

export default function ResizeTab({ host, files }: { host?: ImageToolsHost; files?: ArchiveHost }) {
  const [input, setInput] = useStored('resize.input');
  const [archive, setArchive] = useStored('resize.archive');
  const [output, setOutput] = useStored('resize.output');
  const [maxSide, setMaxSide] = useStored('resize.maxSide');
  const [width, setWidth] = useStored('resize.width');
  const [height, setHeight] = useStored('resize.height');
  const [options, setOptions] = useState(DEFAULT_CONVERT);
  const [overwrite, setOverwrite] = useState(false);
  const { busy, error, result, run } = useImageTask<ImageProcessResult>();
  const entriesId = useId();
  const fromArchive = archive.trim() !== '';

  const sizesValid = (maxSide.trim() !== '' ? [maxSide] : [width, height]).every(value => blankOrIntegerIn(value, 1, MAX_SIDE));
  const canRun = !busy && !!host?.Process && input.trim() !== '' && output.trim() !== ''
    && sizesValid && blankOrIntegerIn(options.colours, 2, 256);

  const convert = () => {
    if (!host?.Process || !canRun) return;
    const request: ImageProcessRequest = { input: input.trim(), output: output.trim(), overwrite, ...convertOptions(options) };
    if (fromArchive) request.archive = archive.trim();
    const longest = integerIn(maxSide, 1, MAX_SIDE);
    if (longest !== undefined) {
      request.max_side = longest;
    } else {
      request.width = integerIn(width, 1, MAX_SIDE);
      request.height = integerIn(height, 1, MAX_SIDE);
    }
    void run(() => host.Process(request));
  };

  const browseInput = async () => {
    const path = await files?.BrowseForFile('Select a DDS or PNG image', IMAGE_DIALOG_FILTER);
    if (path) setInput(path);
  };
  const browseOutput = async () => {
    const path = await files?.BrowseForSave('Save the converted image as', `${DDS_DIALOG_FILTER}|PNG image (*.png)|*.png`);
    if (path) setOutput(path);
  };

  return (
    <>
      <ArchiveRow host={host} files={files} archive={archive} onArchive={setArchive} entriesId={entriesId} />
      <PathRow label="Source image" value={input} onChange={setInput} list={entriesId}
        placeholder={fromArchive ? 'Entry path inside the archive…' : 'Source .dds or .png…'}>
        {!fromArchive && <button className="sidebar-action-btn" onClick={browseInput}><FolderOpen size={13} /> Source…</button>}
      </PathRow>
      <PathRow label="Output image" value={output} onChange={setOutput} placeholder="Output .dds or .png…">
        <button className="sidebar-action-btn" onClick={browseOutput}>Save as…</button>
      </PathRow>
      <div className="archive-toolbar">
        <label>Longest side{' '}
          <input className="image-tools-number" value={maxSide} onChange={e => setMaxSide(e.target.value)} placeholder="keep" inputMode="numeric" />
        </label>
        <label>or width{' '}
          <input className="image-tools-number" value={width} onChange={e => setWidth(e.target.value)}
            disabled={maxSide.trim() !== ''} placeholder="keep" inputMode="numeric" />
        </label>
        <label>height{' '}
          <input className="image-tools-number" value={height} onChange={e => setHeight(e.target.value)}
            disabled={maxSide.trim() !== ''} placeholder="keep" inputMode="numeric" />
        </label>
        <Check label="Replace existing file" checked={overwrite} onChange={setOverwrite} />
        <button className="papyrus-run" onClick={convert} disabled={!canRun}>{busy ? 'Converting…' : 'Convert'}</button>
      </div>
      <ConvertFields values={options} onChange={setOptions} />
      <div className="archive-body">
        <ErrorBanner error={error} />
        {result && <ResizeResult result={result} />}
      </div>
    </>
  );
}
