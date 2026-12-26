import { useEffect, useMemo, useState } from 'react';
import { AlertTriangle, ClipboardCheck, Info, X, XCircle } from 'lucide-react';
import { getNif } from '../../core/backend';
import {
  DEFAULT_CHECKS, DEFAULT_LIMITS, limitFromText, meterPercent, meterState, parseLoadOrderReport, rowMatches,
  type LoadOrderReport, type LoadOrderReportRow, type ReportSeverity,
} from './loadOrderReportModel';
import '../papyrus/PapyrusPanel.css';
import './LoadOrderReportPanel.css';

const LS = (key: string, fallback: number) => {
  const stored = localStorage.getItem('loadOrderReport.' + key);
  return stored === null ? String(fallback) : stored;
};

function SeverityIcon({ severity }: { severity: ReportSeverity }) {
  if (severity === 'error') return <XCircle size={14} />;
  return severity === 'warning' ? <AlertTriangle size={14} /> : <Info size={14} />;
}

function Meter({ label, used, limit }: { label: string; used: number; limit: number }) {
  const state = meterState(used, limit);
  return (
    <div className={`lor-meter lor-meter-${state}`} data-testid={`lor-meter-${label}`}>
      <div className="lor-meter-head">
        <span>{label}</span>
        <span>{limit > 0 ? `${used} / ${limit}` : `${used} (no limit set)`}</span>
      </div>
      <div className="lor-meter-track"><div className="lor-meter-fill" style={{ width: `${meterPercent(used, limit)}%` }} /></div>
    </div>
  );
}

function Row({ row }: { row: LoadOrderReportRow }) {
  return (
    <tr className={`lor-row lor-row-${row.severity}`}>
      <td className="lor-sev"><SeverityIcon severity={row.severity} /> {row.severity}</td>
      <td>{row.plugin === '' ? 'Load order' : row.plugin}</td>
      <td><span className="lor-code">{row.code}</span></td>
      <td>
        {row.message}
        {row.count > 1 || row.examples.length > 0 ? (
          <details className="lor-examples">
            <summary>{row.count} affected</summary>
            <ul>{row.examples.map(example => <li key={example}>{example}</li>)}</ul>
          </details>
        ) : null}
      </td>
    </tr>
  );
}

function ReportBody({ report, rows }: { report: LoadOrderReport; rows: LoadOrderReportRow[] }) {
  return (
    <>
      <div className="lor-meters">
        <Meter label="Full plugins" used={report.counts.fullPlugins} limit={report.limits.fullPlugins} />
        <Meter label="Light plugins" used={report.counts.lightPlugins} limit={report.limits.lightPlugins} />
        <Meter label="BA2 archives" used={report.counts.ba2Archives} limit={report.limits.ba2Archives} />
      </div>
      <div className="lor-summary">
        {report.errors} errors, {report.warnings} warnings, {report.infos} notes
        {report.skippedArchives > 0 ? `; ${report.skippedArchives} unreadable archives skipped` : ''}
      </div>
      {report.truncated && (
        <div className="papyrus-warn">
          The scan stopped at the model check limit, so some loose NIF files were not checked. Set Model checks to 0 to check them all.
        </div>
      )}
      {report.rows.length === 0 ? (
        <div className="lor-empty">No problems found in the checked load order.</div>
      ) : rows.length === 0 ? (
        <div className="lor-empty">No findings match the filter.</div>
      ) : (
        <table className="lor-table">
          <thead><tr><th>Severity</th><th>Plugin</th><th>Check</th><th>Finding</th></tr></thead>
          <tbody>{rows.map(row => <Row key={`${row.plugin}|${row.code}`} row={row} />)}</tbody>
        </table>
      )}
    </>
  );
}

export default function LoadOrderReportPanel({ onClose }: { onClose: () => void }) {
  const [full, setFull] = useState(() => LS('full', DEFAULT_LIMITS.fullPlugins));
  const [light, setLight] = useState(() => LS('light', DEFAULT_LIMITS.lightPlugins));
  const [ba2, setBa2] = useState(() => LS('ba2', DEFAULT_LIMITS.ba2Archives));
  const [models, setModels] = useState(() => LS('models', DEFAULT_CHECKS.models));
  const [textures, setTextures] = useState(() => LS('textures', DEFAULT_CHECKS.textures));
  const [filter, setFilter] = useState('');
  const [report, setReport] = useState<LoadOrderReport | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [progress, setProgress] = useState<{ done: number; total: number } | null>(null);

  const nif = getNif();
  const unavailable = !nif?.LoadOrderReport;

  useEffect(() => {
    if (!busy || !nif?.LoadOrderReportProgress) return;
    const poll = nif.LoadOrderReportProgress.bind(nif);
    let live = true;
    const timer = setInterval(() => {
      poll().then(text => { if (live) setProgress(JSON.parse(text)); }).catch(() => {});
    }, 1000);
    return () => { live = false; clearInterval(timer); };
  }, [busy, nif]);

  const run = async () => {
    if (!nif?.LoadOrderReport) return;
    const limits = [
      limitFromText(full, DEFAULT_LIMITS.fullPlugins),
      limitFromText(light, DEFAULT_LIMITS.lightPlugins),
      limitFromText(ba2, DEFAULT_LIMITS.ba2Archives),
      limitFromText(models, DEFAULT_CHECKS.models),
      limitFromText(textures, DEFAULT_CHECKS.textures),
    ];
    ['full', 'light', 'ba2', 'models', 'textures'].forEach((key, index) =>
      localStorage.setItem('loadOrderReport.' + key, String(limits[index])));
    setBusy(true);
    setProgress(null);
    setError('');
    try {
      setReport(parseLoadOrderReport(await nif.LoadOrderReport(limits[0], limits[1], limits[2], limits[3], limits[4])));
    } catch (e) {
      setReport(null);
      setError('Report failed: ' + (e instanceof Error ? e.message : String(e)));
    } finally {
      setBusy(false);
    }
  };

  const rows = useMemo(() => (report?.rows ?? []).filter(row => rowMatches(row, filter)), [report, filter]);

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel lor-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><ClipboardCheck size={16} /> Load order report</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {unavailable && <div className="papyrus-warn">Load order report bridge not available -- run the desktop app (not the browser dev server).</div>}

        <div className="lor-toolbar">
          <label>Full plugin limit
            <input className="lor-number" inputMode="numeric" value={full} onChange={e => setFull(e.target.value)} />
          </label>
          <label>Light plugin limit
            <input className="lor-number" inputMode="numeric" value={light} onChange={e => setLight(e.target.value)} />
          </label>
          <label>BA2 limit (0 = none)
            <input className="lor-number" inputMode="numeric" value={ba2} onChange={e => setBa2(e.target.value)} />
          </label>
          <label title="Models and materials checked per plugin, including what they name inside them">Model checks per plugin (0 = all)
            <input className="lor-number" inputMode="numeric" value={models} onChange={e => setModels(e.target.value)} />
          </label>
          <label title="Textures checked per plugin">Texture checks per plugin (0 = all)
            <input className="lor-number" inputMode="numeric" value={textures} onChange={e => setTextures(e.target.value)} />
          </label>
          <button className="papyrus-run" onClick={run} disabled={busy || unavailable}>
            {busy ? 'Checking…' : 'Run report'}
          </button>
          <input className="lor-filter" value={filter} onChange={e => setFilter(e.target.value)}
                 placeholder="Filter plugins or findings…" />
        </div>

        <div className="lor-body">
          {error && <div className="papyrus-banner error"><XCircle size={15} /><span className="papyrus-banner-text">{error}</span></div>}
          {!report && !error && <div className="lor-empty">{busy ? (progress && progress.total > 0 ? `Checked ${progress.done} of ${progress.total} plugins…` : 'Checking every plugin in the load order. A large modlist can take a few minutes.') : 'Load a modlist, then run the report.'}</div>}
          {report && <ReportBody report={report} rows={rows} />}
        </div>
      </div>
    </div>
  );
}
