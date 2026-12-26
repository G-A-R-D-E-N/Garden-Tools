import { useEffect, useMemo, useState } from 'react';
import { errorText } from './errors';
import { formatCheckRows, nonPersistentTargets, TRUNCATED, type CheckErrorsRequest, type CheckRow, type CheckScope } from './checkErrors';
import './CheckErrorsDialog.css';
import { focusOnMount } from './overlay';

type RunResult = { req: CheckErrorsRequest; scope: CheckScope; rows?: CheckRow[]; error?: string };

function useCheckRun(req: CheckErrorsRequest) {
  const [scope, setScope] = useState<CheckScope>('plugin');
  const [result, setResult] = useState<RunResult | null>(null);
  const [runs, setRuns] = useState(0);

  useEffect(() => {
    let live = true;
    const selection = scope === 'record' ? { formKey: req.record?.formKey }
      : scope === 'group' ? { signature: req.record?.type } : {};
    req.run(selection).then(
      rows => { if (live) setResult({ req, scope, rows }); },
      e => { if (live) setResult({ req, scope, error: errorText(e) }); });
    return () => { live = false; };
  }, [scope, req, runs]);

  const current = result && result.req === req && result.scope === scope ? result : null;
  return {
    scope,
    setScope,
    rerun: () => setRuns(n => n + 1),
    rows: current?.rows ?? null,
    error: current?.error ?? '',
  };
}

export default function CheckErrorsDialog({ req, onClose }: { req: CheckErrorsRequest; onClose: () => void }) {
  const { scope, setScope, rerun, rows, error } = useCheckRun(req);
  const [severity, setSeverity] = useState('all');
  const [filter, setFilter] = useState('');
  const [fixing, setFixing] = useState(false);
  const [fixNote, setFixNote] = useState('');

  const findings = useMemo(() => (rows ?? []).filter(row => row.Code !== TRUNCATED), [rows]);
  const truncated = (rows ?? []).find(row => row.Code === TRUNCATED);
  const errors = findings.filter(row => row.Severity === 'error').length;
  const visible = useMemo(() => {
    const needle = filter.trim().toLowerCase();
    return findings.filter(row => (severity === 'all' || row.Severity === severity)
      && (!needle || `${row.Code} ${row.Detail} ${row.FormKey} ${row.Subrecord} ${row.Message}`.toLowerCase().includes(needle)));
  }, [findings, severity, filter]);
  const targets = useMemo(() => nonPersistentTargets(visible), [visible]);

  const makePersistent = async () => {
    if (!req.makePersistent || targets.length === 0) return;
    setFixing(true);
    try {
      setFixNote(await req.makePersistent(targets));
      rerun();
    } catch (e) {
      setFixNote(`Make persistent failed: ${errorText(e)}`);
    } finally {
      setFixing(false);
    }
  };

  return (
    <div className="ptd-overlay" onClick={onClose}>
      <div className="ptd-modal glass-panel ced-modal" role="dialog" aria-label="Check for errors"
           onClick={e => e.stopPropagation()}
           tabIndex={-1} ref={focusOnMount}
           onKeyDown={e => { if (e.key === 'Escape') { e.stopPropagation(); onClose(); } }}>
        <div className="ptd-header">
          <span className="ptd-title">Check for errors: {req.plugin}</span>
          <button className="ptd-close" onClick={onClose} title="Close">×</button>
        </div>
        <div className="ced-bar">
          {req.record && <ScopeSelect record={req.record} scope={scope} onScope={setScope} />}
          <select aria-label="Severity" value={severity} onChange={e => setSeverity(e.target.value)}>
            <option value="all">Errors and warnings</option>
            <option value="error">Errors</option>
            <option value="warning">Warnings</option>
          </select>
          <input aria-label="Filter findings" placeholder="Filter" value={filter} onChange={e => setFilter(e.target.value)} />
          <button className="ptd-btn" disabled={visible.length === 0}
                  onClick={() => { void navigator.clipboard?.writeText(formatCheckRows(visible)); }}>Copy</button>
          {req.makePersistent && targets.length > 0 && (
            <button className="ptd-btn" disabled={fixing} onClick={() => { void makePersistent(); }}
                    title={`Mark ${targets.join(', ')} Persistent in ${req.plugin}`}>
              Make {targets.length} target(s) persistent
            </button>
          )}
        </div>
        {fixNote && <div className="ptd-desc">{fixNote}</div>}
        {error && <div className="ptd-note ptd-note-warn">Check failed: {error}</div>}
        {rows === null && !error && <div className="ptd-desc">Checking…</div>}
        {rows !== null && (
          <div className="ptd-desc">
            {findings.length === 0 ? 'No errors found.' : `${errors} error(s), ${findings.length - errors} warning(s).`}
            {truncated && ` ${truncated.Message}`}
          </div>
        )}
        <FindingList rows={visible} onOpenRecord={req.onOpenRecord} />
      </div>
    </div>
  );
}

function ScopeSelect({ record, scope, onScope }: {
  record: NonNullable<CheckErrorsRequest['record']>; scope: CheckScope; onScope: (next: CheckScope) => void;
}) {
  return (
    <select aria-label="Scope" value={scope} onChange={e => onScope(e.target.value as CheckScope)}>
      <option value="plugin">Whole plugin</option>
      <option value="record">This record ({record.formKey})</option>
      <option value="group">All {record.type} records</option>
    </select>
  );
}

function FindingList({ rows, onOpenRecord }: { rows: CheckRow[]; onOpenRecord: CheckErrorsRequest['onOpenRecord'] }) {
  return (
    <ul className="ced-list">
      {rows.map((row, i) => (
        <li key={i} className={`ced-row ced-${row.Severity}`}>
          <button className="ced-open" disabled={!onOpenRecord || !row.FormKey}
                  onClick={() => onOpenRecord?.(row.FormKey, row.Plugin)}
                  title={onOpenRecord ? `Open ${row.FormKey}` : undefined}>{row.FormKey || row.Plugin}</button>
          <span className="ced-code">{row.Code}{row.Detail ? ` (${row.Detail})` : ''}</span>
          <span className="ced-msg">{row.Subrecord ? `${row.Subrecord} -> ` : ''}{row.Message}</span>
        </li>
      ))}
    </ul>
  );
}
