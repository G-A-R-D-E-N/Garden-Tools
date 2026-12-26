import { useState } from 'react';
import { extractDataFile, type DataFileRow, type DataFileSource } from './dataFilesClient';

function sourceName(source: DataFileSource): string {
  if (source.kind !== 'archive') return 'loose file';
  return source.path.split(/[\\/]/).pop() ?? source.path;
}

/** Every mod or archive that supplies one file, so a losing copy can still be opened or extracted. */
export default function DataSourceList({ row, disabled, onOpen, onClose }: {
  row: DataFileRow;
  disabled?: boolean;
  onOpen?: (source: DataFileSource, overwrite: boolean) => void;
  onClose: () => void;
}) {
  const [overwrite, setOverwrite] = useState(false);
  const [busy, setBusy] = useState(false);
  const [status, setStatus] = useState('');
  const [error, setError] = useState('');

  const extract = async (source: DataFileSource) => {
    setBusy(true);
    setStatus('');
    setError('');
    try {
      setStatus(`Extracted ${source.label} copy to ${await extractDataFile(row.path, source, overwrite)}`);
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err));
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="dfb-sources" role="group" aria-label={`Sources for ${row.path}`}>
      <div className="dfb-bar">
        <span className="dfb-path">{row.path}</span>
        <label className="dfb-conflicts">
          <input type="checkbox" checked={overwrite} onChange={event => setOverwrite(event.target.checked)} /> Overwrite in the output folder
        </label>
        <button type="button" className="button" onClick={onClose}>Close</button>
      </div>
      <ul>
        {row.sources?.map((source, index) => (
          <li key={`${index}|${source.path}`}>
            <span className="dfb-path" title={source.path}>{source.label}</span>
            <span className="dfb-source">{sourceName(source)}{source.winner ? ' (winner)' : ''}</span>
            {onOpen && (
              <button
                type="button" className="button" disabled={disabled || busy}
                aria-label={`Open copy from ${source.label}`} onClick={() => onOpen(source, overwrite)}
              >
                Open
              </button>
            )}
            <button
              type="button" className="button" disabled={disabled || busy}
              aria-label={`Extract copy from ${source.label}`} onClick={() => void extract(source)}
            >
              Extract
            </button>
          </li>
        ))}
      </ul>
      {status && <div className="dfb-note" role="status">{status}</div>}
      {error && <div className="dfb-error" role="alert">{error}</div>}
    </div>
  );
}
