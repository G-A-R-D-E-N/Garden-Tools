import { useMemo, useState } from 'react';
import { FileSearch, X, XCircle, AlertTriangle } from 'lucide-react';
import { getPapyrusLog, type PapyrusLogReport, type ScriptShadowReport } from '../../core/backend';
import {
  describeForm, filterGroups, formatBytes, formatFormId, formatUnix, SCRIPT_STATUS_TEXT, shadowVerdict,
} from './papyrusLogModel';
import '../papyrus/PapyrusPanel.css';
import './PapyrusLogPanel.css';

type Tab = 'log' | 'shadows';

function message(error: unknown): string {
  return error instanceof Error ? error.message : String(error);
}

function LogReport({ report, filter }: { report: PapyrusLogReport; filter: string }) {
  const groups = useMemo(() => filterGroups(report.groups, filter), [report.groups, filter]);
  return (
    <>
      <div className="plog-summary">
        <span className="plog-stat"><b>{report.lines.toLocaleString()}</b> lines</span>
        <span className="plog-stat plog-stat-error"><b>{report.errors.toLocaleString()}</b> errors</span>
        <span className="plog-stat plog-stat-warning"><b>{report.warnings.toLocaleString()}</b> warnings</span>
        <span className="plog-stat"><b>{report.info.toLocaleString()}</b> other lines</span>
      </div>
      {report.truncated && <div className="papyrus-warn">The log is larger than 32 MiB. Only its end was read.</div>}
      {report.droppedEvents > 0 && (
        <div className="papyrus-warn">{report.droppedEvents.toLocaleString()} further distinct events were not listed; narrow the log to see them.</div>
      )}
      {report.warningsText.map(text => <div key={text} className="plog-note">{text}</div>)}
      {report.unreadableArchives.length > 0 && (
        <div className="papyrus-warn">Could not open: {report.unreadableArchives.join(', ')}. Scripts in these archives show as not found.</div>
      )}

      <div className="plog-section-head">Grouped problems ({groups.length.toLocaleString()})</div>
      {groups.length === 0 && <div className="plog-empty">{report.groups.length === 0 ? 'No errors or warnings in this log.' : 'No group matches the filter.'}</div>}
      {groups.map((group, index) => (
        <details key={`${group.category}-${group.firstLine}-${index}`} className={`plog-group plog-group-${group.level}`}>
          <summary>
            <span className="plog-count">{group.count.toLocaleString()}x</span>
            <span className="plog-level">{group.level}</span>
            <span className="plog-title">{group.title}</span>
            <span className="plog-message">{group.message}</span>
          </summary>
          <div className="plog-detail">
            {group.hint && <div className="plog-hint">{group.hint}</div>}
            <div className="plog-meta">
              Lines {group.firstLine.toLocaleString()} to {group.lastLine.toLocaleString()}
              {group.firstTime ? `, first ${group.firstTime}` : ''}
              {group.lastTime && group.lastTime !== group.firstTime ? `, last ${group.lastTime}` : ''}
            </div>
            {group.stack.length > 0 && (
              <ol className="plog-stack">
                {group.stack.map((frame, frameIndex) => (
                  <li key={frameIndex}>
                    <code>{frame.descriptor}.{frame.script}.{frame.function}()</code>
                    {frame.sourceFile ? ` - ${frame.sourceFile} line ${frame.line}` : ''}
                  </li>
                ))}
              </ol>
            )}
            {group.scripts.length > 0 && <div className="plog-meta">Scripts: {group.scripts.join(', ')}</div>}
            {group.formIds.length > 0 && (
              <div className="plog-meta">Records: {group.formIds.map(formatFormId).join(', ')}</div>
            )}
          </div>
        </details>
      ))}

      <div className="plog-section-head">Scripts named in the log ({report.scripts.length.toLocaleString()})</div>
      {report.scripts.length === 0 ? <div className="plog-empty">No script names found.</div> : (
        <table className="plog-table">
          <thead><tr><th>Script</th><th>Status</th><th>Served by</th></tr></thead>
          <tbody>
            {report.scripts.map(script => (
              <tr key={script.name} className={script.status === 'missing' ? 'plog-row-bad' : ''}>
                <td>{script.name}</td>
                <td>{SCRIPT_STATUS_TEXT[script.status]}</td>
                <td>{script.archive}{script.shadowsArchive ? ' (loose copy overrides a BA2 copy)' : ''}</td>
              </tr>
            ))}
          </tbody>
        </table>
      )}

      <div className="plog-section-head">Records named in the log ({report.forms.length.toLocaleString()})</div>
      {report.forms.length === 0 ? <div className="plog-empty">No form references found.</div> : (
        <table className="plog-table">
          <thead><tr><th>Reference</th><th>Record</th><th>Winner</th></tr></thead>
          <tbody>
            {report.forms.map(form => (
              <tr key={form.raw}>
                <td>{formatFormId(form.raw)}</td>
                <td>{describeForm(form)}</td>
                <td>{form.winnerPlugin}</td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
    </>
  );
}

function ShadowReport({ report }: { report: ScriptShadowReport }) {
  return (
    <>
      <div className="plog-summary">
        <span className="plog-stat"><b>{report.looseScripts.toLocaleString()}</b> loose scripts</span>
        <span className="plog-stat"><b>{report.archivesChecked.toLocaleString()}</b> archives checked</span>
        <span className="plog-stat plog-stat-warning"><b>{report.shadows.length.toLocaleString()}</b> shadowing an archive</span>
      </div>
      {report.scanError && <div className="papyrus-warn">Scan incomplete: {report.scanError}. The list below may be missing scripts.</div>}
      {!report.scriptsFolderFound && !report.scanError && <div className="papyrus-warn">The Data folder has no Scripts folder, so no loose script can shadow an archive.</div>}
      {report.unreadableArchives.length > 0 && (
        <div className="papyrus-warn">Could not open: {report.unreadableArchives.join(', ')}. Their scripts were not compared.</div>
      )}
      {report.scriptsFolderFound && !report.scanError && report.shadows.length === 0 && (
        <div className="plog-empty">No loose script overrides a script inside a loaded archive.</div>
      )}
      {report.shadows.length > 0 && (
        <table className="plog-table">
          <thead><tr><th>Script</th><th>Loose file</th><th>Archive copy</th><th>Result</th></tr></thead>
          <tbody>
            {report.shadows.map(shadow => (
              <tr key={shadow.script}>
                <td>{shadow.script}</td>
                <td>{shadow.looseFile}<br />{formatBytes(shadow.looseSize)}, {formatUnix(shadow.looseModifiedUnix)}</td>
                <td>
                  {shadow.archiveCopies.map(copy => (
                    <div key={copy.archive}>{copy.archive}: {formatBytes(copy.size)}, {formatUnix(copy.archiveModifiedUnix)}</div>
                  ))}
                </td>
                <td>{shadowVerdict(shadow)}</td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
    </>
  );
}

function useLogRuns(host: ReturnType<typeof getPapyrusLog>) {
  const [report, setReport] = useState<PapyrusLogReport | null>(null);
  const [shadows, setShadows] = useState<ScriptShadowReport | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');

  const analyze = async (path: string, text: string) => {
    if (!host) return;
    setBusy(true);
    setError('');
    try {
      setReport(await host.AnalyzeLog(path.trim(), text));
    } catch (e) {
      setReport(null);
      setError('Analysis failed: ' + message(e));
    } finally {
      setBusy(false);
    }
  };

  const scanShadows = async () => {
    if (!host) return;
    setBusy(true);
    setError('');
    try {
      setShadows(await host.ScriptShadows());
    } catch (e) {
      setShadows(null);
      setError('Shadow scan failed: ' + message(e));
    } finally {
      setBusy(false);
    }
  };

  return { report, shadows, busy, error, analyze, scanShadows };
}

function Tabs({ tab, setTab }: { tab: Tab; setTab: (tab: Tab) => void }) {
  return (
    <div className="plog-tabs" role="tablist">
      <button role="tab" aria-selected={tab === 'log'} className={tab === 'log' ? 'plog-tab plog-tab-active' : 'plog-tab'}
              onClick={() => setTab('log')}>Log report</button>
      <button role="tab" aria-selected={tab === 'shadows'} className={tab === 'shadows' ? 'plog-tab plog-tab-active' : 'plog-tab'}
              onClick={() => setTab('shadows')}>Loose script shadows</button>
    </div>
  );
}

interface LogInput {
  logPath: string;
  setLogPath: (value: string) => void;
  text: string;
  setText: (value: string) => void;
  filter: string;
  setFilter: (value: string) => void;
}

function LogToolbar({ input, busy, canAnalyze, onAnalyze }: { input: LogInput; busy: boolean; canAnalyze: boolean; onAnalyze: () => void }) {
  return (
    <div className="plog-toolbar">
      <input className="plog-input" value={input.logPath} onChange={e => input.setLogPath(e.target.value)}
             placeholder="Path to Papyrus.0.log (or paste the text below)" aria-label="Papyrus log path" />
      <button className="papyrus-run" onClick={onAnalyze} disabled={!canAnalyze}>{busy ? 'Reading…' : 'Analyze'}</button>
      <textarea className="plog-text" value={input.text} onChange={e => input.setText(e.target.value)} rows={4}
                placeholder="Or paste the log text here. Pasted text is used instead of the path." aria-label="Papyrus log text" />
      <input className="plog-input" value={input.filter} onChange={e => input.setFilter(e.target.value)}
             placeholder="Filter groups by message or script…" aria-label="Filter groups" />
    </div>
  );
}

function ReportBody({ tab, runs, filter }: { tab: Tab; runs: ReturnType<typeof useLogRuns>; filter: string }) {
  const { report, shadows, error } = runs;
  return (
    <div className="plog-body">
      {error && <div className="papyrus-banner error"><XCircle size={15} /><span className="papyrus-banner-text">{error}</span></div>}
      {tab === 'log' && !report && !error && (
        <div className="plog-empty">Give a log path or paste the text, then press Analyze.</div>
      )}
      {tab === 'log' && report && <LogReport report={report} filter={filter} />}
      {tab === 'shadows' && !shadows && !error && (
        <div className="plog-empty"><AlertTriangle size={14} /> Press Scan to compare loose scripts with the loaded archives.</div>
      )}
      {tab === 'shadows' && shadows && <ShadowReport report={shadows} />}
    </div>
  );
}

export default function PapyrusLogPanel({ onClose }: { onClose: () => void }) {
  const [tab, setTab] = useState<Tab>('log');
  const [logPath, setLogPath] = useState('');
  const [text, setText] = useState('');
  const [filter, setFilter] = useState('');

  const host = getPapyrusLog();
  const runs = useLogRuns(host);
  const { busy } = runs;
  const canAnalyze = !!host && !busy && (logPath.trim() !== '' || text.trim() !== '');

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel plog-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><FileSearch size={16} /> Papyrus log</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {!host && <div className="papyrus-warn">Papyrus log bridge not available -- run the desktop app (not the browser dev server).</div>}

        <Tabs tab={tab} setTab={setTab} />

        {tab === 'log' && (
          <LogToolbar input={{ logPath, setLogPath, text, setText, filter, setFilter }} busy={busy} canAnalyze={canAnalyze}
            onAnalyze={() => void runs.analyze(logPath, text)} />
        )}
        {tab === 'shadows' && (
          <div className="plog-toolbar">
            <button className="papyrus-run" onClick={runs.scanShadows} disabled={!host || busy}>{busy ? 'Scanning…' : 'Scan Data\\Scripts'}</button>
            <span className="plog-hint">Lists loose .pex files that override a copy in a loaded BA2.</span>
          </div>
        )}

        <ReportBody tab={tab} runs={runs} filter={filter} />
      </div>
    </div>
  );
}
