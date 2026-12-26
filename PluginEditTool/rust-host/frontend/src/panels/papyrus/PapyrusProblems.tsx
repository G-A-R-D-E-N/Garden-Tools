import type { PapyrusDiagnostic } from '../../core/backend';
import type { PapyrusAnalysis } from './usePapyrusAnalysis';
import type { PapyrusDocument } from './usePapyrusDocument';

interface Props {
  diagnostics: PapyrusDiagnostic[];
  check: PapyrusAnalysis;
  doc: PapyrusDocument;
}

function DiagnosticRows({ diagnostics, check, doc }: Props) {
  if (check.analysis?.error) return <div className="papyrus-log-row err">{check.analysis.error}</div>;
  if (diagnostics.length === 0) return <div className="papyrus-log-empty">{doc.buffer.trim() ? 'No errors.' : 'Nothing to check yet.'}</div>;
  return diagnostics.map((d, i) => (
    <button key={i} className={`papyrus-log-row problem ${d.severity === 'error' ? 'err' : 'warn'}`}
            onClick={() => doc.revealRange(d.start, d.length)}>
      <span className="papyrus-problem-pos">{d.line}:{d.column}</span>
      <span className="papyrus-problem-code">{d.code}</span>
      <span>{d.message}</span>
    </button>
  ));
}

export function PapyrusProblems(props: Props) {
  const { diagnostics, check, doc } = props;
  const { liveCheck } = check;
  const checking = doc.buffer.trim() !== '' && liveCheck?.text !== doc.buffer;
  const liveSkipped = liveCheck && !liveCheck.complete && !liveCheck.diagnostics?.length && !liveCheck.error;
  const hints = liveCheck?.hints ?? [];
  return (
    <>
      <div className="papyrus-log-head">
        <span>PROBLEMS ({diagnostics.length}){checking && <span className="papyrus-outline-busy"> checking…</span>}</span>
        <span className="papyrus-hint">{liveCheck?.complete
          ? 'names and types are checked as you type -- a clean result is not proof it compiles'
          : 'syntax only -- this does not type-check, so a clean result is not proof it compiles'}</span>
      </div>
      <div className="papyrus-log-body">
        {liveCheck?.error && <div className="papyrus-log-row err">{liveCheck.error}</div>}
        {liveSkipped && <div className="papyrus-hint">Name and type checks were skipped: a script this one refers to is not on the import roots.</div>}
        <DiagnosticRows {...props} />
        {hints.map((h, i) => (
          <button key={`hint-${i}`} className="papyrus-log-row problem hint" onClick={() => doc.revealRange(h.start, h.length)}>
            <span className="papyrus-problem-pos">{h.line}:{h.column}</span>
            <span className="papyrus-problem-code">{h.code}</span>
            <span>{h.message}</span>
          </button>
        ))}
      </div>
    </>
  );
}
