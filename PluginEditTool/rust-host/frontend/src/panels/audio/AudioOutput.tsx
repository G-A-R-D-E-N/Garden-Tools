import { CheckCircle2, FolderOpen, XCircle } from 'lucide-react';
import { makeBanner } from './audioModel';

export default function AudioOutput({ result, lastOutDir, log, onOpenFolder, onClear }: {
  result: string; lastOutDir: string; log: string[]; onOpenFolder: () => void; onClear: () => void;
}) {
  const banner = result ? makeBanner(result) : null;
  return (
    <div className="audio-output">
      {banner && (
        <div className={`audio-banner ${banner.kind}`}>
          {banner.kind === 'ok' ? <CheckCircle2 size={15} /> : <XCircle size={15} />}
          <span className="audio-banner-text">{banner.text}</span>
          {lastOutDir && <button className="audio-openfolder" onClick={onOpenFolder} title={lastOutDir}><FolderOpen size={13} /> Open folder</button>}
        </div>
      )}
      <div className="audio-output-head">
        <span>OUTPUT</span>
        {result && <button className="audio-copy" onClick={() => void navigator.clipboard?.writeText(result).catch(() => {})}>Copy</button>}
      </div>
      <pre className="audio-output-body">
        {result || 'Pick a source (or drag one in) and run.'}
      </pre>
      <div className="audio-log-head">
        <span>LOG ({log.length})</span>
        {log.length > 0 && <button className="audio-copy" onClick={onClear}>Clear</button>}
      </div>
      <div className="audio-log-body">
        {log.length === 0 ? <div className="audio-log-empty">No runs yet.</div>
          : log.map((l, i) => <div key={i} className={`audio-log-row ${l.includes('✗') ? 'err' : 'ok'}`}>{l}</div>)}
      </div>
    </div>
  );
}
