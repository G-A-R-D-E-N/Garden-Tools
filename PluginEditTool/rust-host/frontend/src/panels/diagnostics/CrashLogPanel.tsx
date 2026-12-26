import { useRef, useState } from 'react';
import { Bug, Copy, X, XCircle } from 'lucide-react';
import { getDiagnostics, getNif, type CrashAnalysis, type CrashAsset } from '../../core/backend';
import { meshAssetPath } from '../../assetBrowser/sources/assetSources';
import { reportText } from './crashReportText';
import { AssetSection, FindingSections, PluginDiffSection, RecordSection, SuspectSection } from './CrashLogSections';
import { CrashLogDetails } from './CrashLogDetails';
import '../papyrus/PapyrusPanel.css';
import './CrashLogPanel.css';

const LS_PATH = 'crashlog.path';

interface Props {
  onClose: () => void;
  onOpenRecord?: (formKey: string, plugin: string) => void;
  onOpenMesh?: (nifPath: string) => void;
}

function CrashSummary({ result }: { result: CrashAnalysis }) {
  return (
    <div className="crashlog-summary">
      <div><b>{result.logger || 'Unknown logger'}</b> {result.loggerVersion} {result.gameVersion && <span>(game {result.gameVersion})</span>}</div>
      <div className="crashlog-exception">{result.exception || 'No exception line'} {result.accessDetail}</div>
      <div>at <code>{result.crashAddress || '?'}</code> in <b>{result.crashModule || 'unknown module'}</b> {result.crashOffset && <code>+{result.crashOffset}</code>}</div>
    </div>
  );
}

function useCopyReport(result: CrashAnalysis | null) {
  const [copyStatus, setCopyStatus] = useState('');

  const copyReport = async () => {
    if (!result) return;
    try {
      const clipboard = typeof navigator === 'undefined' ? undefined : navigator.clipboard;
      if (!clipboard || typeof clipboard.writeText !== 'function') throw new Error('the clipboard is not available');
      await clipboard.writeText(reportText(result));
      setCopyStatus('Copied the report.');
    } catch (e) {
      setCopyStatus('Copy failed: ' + (e instanceof Error ? e.message : String(e)));
    }
  };

  return { copyStatus, setCopyStatus, copyReport };
}

interface InputProps {
  input: { path: string; setPath: (v: string) => void; text: string; setText: (v: string) => void; setError: (v: string) => void };
  busy: boolean;
  ready: { host: ReturnType<typeof getDiagnostics>; hasInput: boolean };
  analyze: () => Promise<void>;
}

function CrashLogInput({ input, busy, ready, analyze }: InputProps) {
  const { path, setPath, text, setText, setError } = input;
  return (
    <>
      <div className="crashlog-toolbar">
        <input className="crashlog-path" value={path} onChange={e => setPath(e.target.value)}
               placeholder="Path to a Buffout 4 or Crash Logger .log file, or paste the text below…"
               onKeyDown={e => { if (e.key === 'Enter') void analyze(); }} />
        <button className="papyrus-run" onClick={() => void analyze()} disabled={busy || !ready.host || !ready.hasInput}>
          {busy ? 'Reading…' : 'Analyze'}
        </button>
      </div>
      <div className="crashlog-file">
        <label>Open a log file: <input type="file" accept=".log,.txt" aria-label="Open log file"
          onChange={e => {
            const file = e.target.files?.[0];
            if (file) void file.text().then(setText).catch(err => setError('Could not read the file: ' + String(err)));
          }} /></label>
      </div>
      <textarea className="crashlog-text" value={text} onChange={e => setText(e.target.value)}
                placeholder="Paste the log text here (used instead of the path when filled in)" rows={4} />
    </>
  );
}

interface ReportProps {
  result: CrashAnalysis;
  copy: ReturnType<typeof useCopyReport>;
  onOpenRecord: Props['onOpenRecord'];
  openMesh: ((asset: CrashAsset) => Promise<void>) | undefined;
}

function CrashReport({ result, copy, onOpenRecord, openMesh }: ReportProps) {
  return (
    <>
      {!result.recognized && (
        <div className="papyrus-warn">This does not look like a Buffout 4 or Crash Logger log; what could be read is shown below.</div>
      )}
      <CrashSummary result={result} />
      <div className="crashlog-actions">
        <button className="papyrus-run" onClick={() => void copy.copyReport()}><Copy size={13} /> Copy report</button>
        {copy.copyStatus && <span className="crashlog-hint" role="status">{copy.copyStatus}</span>}
      </div>
      {result.warnings.map(warning => <div key={warning} className="crashlog-hint">{warning}</div>)}

      {result.reduced
        ? <SuspectSection findings={result.findings} />
        : <FullSections result={result} onOpenRecord={onOpenRecord} openMesh={openMesh} />}
    </>
  );
}

function FullSections({ result, onOpenRecord, openMesh }: Omit<ReportProps, 'copy'>) {
  return (
    <>
      <FindingSections result={result} />

      <RecordSection records={result.formIds} onOpenRecord={onOpenRecord} />

      <AssetSection result={result} openMesh={openMesh} />

      <PluginDiffSection diff={result.pluginDiff} />

      <CrashLogDetails result={result} />
    </>
  );
}

export default function CrashLogPanel({ onClose, onOpenRecord, onOpenMesh }: Props) {
  const [path, setPath] = useState(() => localStorage.getItem(LS_PATH) ?? '');
  const [text, setText] = useState('');
  const [result, setResult] = useState<CrashAnalysis | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const copy = useCopyReport(result);
  const { setCopyStatus } = copy;

  const host = getDiagnostics();

  const running = useRef(false);
  const hasInput = path.trim() !== '' || text.trim() !== '';

  const analyze = async () => {
    if (!host || running.current || !hasInput) return;
    running.current = true;
    setBusy(true);
    setError('');
    setCopyStatus('');
    localStorage.setItem(LS_PATH, path);
    try {
      setResult(await host.AnalyzeCrashLog(path.trim(), text));
    } catch (e) {
      setResult(null);
      setError('Analysis failed: ' + (e instanceof Error ? e.message : String(e)));
    } finally {
      running.current = false;
      setBusy(false);
    }
  };

  const openMesh = async (asset: CrashAsset) => {
    const nif = getNif();
    if (!nif?.ResolveAsset || !onOpenMesh) return;
    setError('');
    try {
      const row = JSON.parse(await nif.ResolveAsset(meshAssetPath(asset.path), true, 1)) as { ExtractedTo?: string };
      if (row.ExtractedTo) onOpenMesh(row.ExtractedTo);
      else setError(`${asset.path} is not in the loaded data folders or archives.`);
    } catch (e) {
      setError('Could not open the mesh: ' + (e instanceof Error ? e.message : String(e)));
    }
  };

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel crashlog-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Bug size={16} /> Crash log</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {!host && <div className="papyrus-warn">Diagnostics bridge not available -- run the desktop app (not the browser dev server).</div>}

        <CrashLogInput input={{ path, setPath, text, setText, setError }} busy={busy} ready={{ host, hasInput }} analyze={analyze} />

        <div className="crashlog-body">
          {error && <div className="papyrus-banner error"><XCircle size={15} /><span className="papyrus-banner-text">{error}</span></div>}
          {!result && !error && <div className="crashlog-empty">{busy ? 'Reading the log…' : 'Open a crash log to see what it points at in this load order.'}</div>}

          {result && <CrashReport result={result} copy={copy} onOpenRecord={onOpenRecord} openMesh={onOpenMesh ? openMesh : undefined} />}
        </div>
      </div>
    </div>
  );
}
