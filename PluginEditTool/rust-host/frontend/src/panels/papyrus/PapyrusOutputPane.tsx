import { AlertTriangle, CheckCircle2, FolderOpen, XCircle } from 'lucide-react';
import { renderHighlighted, type Mode } from './papyrusPanelHelpers';

export interface PapyrusOutputPaneProps {
  banner: { kind: 'ok' | 'warn' | 'error'; text: string } | null;
  lastOutDir: string;
  openOut: () => void;
  mode: Mode;
  assembly: boolean;
  result: string;
  log: string[];
  onClearLog: () => void;
  onSendToCompiler?: () => void;
}

export function PapyrusOutputPane({
  banner,
  lastOutDir,
  openOut,
  mode,
  assembly,
  result,
  log,
  onClearLog,
  onSendToCompiler,
}: PapyrusOutputPaneProps) {
  return (
    <div className="papyrus-output">
      {banner && (
        <div className={`papyrus-banner ${banner.kind}`}>
          {banner.kind === 'ok' ? <CheckCircle2 size={15} /> : banner.kind === 'warn' ? <AlertTriangle size={15} /> : <XCircle size={15} />}
          <span className="papyrus-banner-text">{banner.text}</span>
          {lastOutDir && <button className="papyrus-openfolder" onClick={openOut} title={lastOutDir}><FolderOpen size={13} /> Open folder</button>}
        </div>
      )}
      <div className="papyrus-output-head">
        <span>OUTPUT -- {mode === 'lookup' ? 'script sources' : mode === 'decompile' ? (assembly ? 'assembly (.pas)' : 'decompiled source (.psc)') : 'compiler'}</span>
        <span className="papyrus-output-actions">
          {onSendToCompiler && <button className="papyrus-copy" onClick={onSendToCompiler}>Send to Compiler</button>}
          {result && <button className="papyrus-copy" onClick={() => navigator.clipboard.writeText(result)}>Copy</button>}
        </span>
      </div>
      <pre className="papyrus-output-body">
        {result ? (mode === 'lookup' ? result : renderHighlighted(result, mode, assembly)) : (mode === 'lookup' ? 'Enter a function or script name and Look Up.' : 'Pick a script (or drag one in) and run.')}
      </pre>
      <div className="papyrus-log-head">
        <span>LOG ({log.length})</span>
        {log.length > 0 && <button className="papyrus-copy" onClick={onClearLog}>Clear</button>}
      </div>
      <div className="papyrus-log-body">
        {log.length === 0 ? <div className="papyrus-log-empty">No runs yet.</div>
          : log.map((l, i) => <div key={i} className={`papyrus-log-row ${l.includes('✗') ? 'err' : 'ok'}`}>{l}</div>)}
      </div>
    </div>
  );
}
