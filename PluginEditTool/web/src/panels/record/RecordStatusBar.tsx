import { useState } from 'react';
import { AlertTriangle, ChevronDown, ChevronUp } from 'lucide-react';
import type { RecordProblem } from '../../core/backend';
import ProblemsList from './ProblemsList';

const plural = (n: number, word: string) => `${n} ${word}${n === 1 ? '' : 's'}`;

export default function RecordStatusBar({ formKey, problems, problemsError, blanks, conflicts, hiddenEmpty, status, onBlankClick }: {
  formKey: string; problems: RecordProblem[] | null; problemsError?: string;
  blanks: number; conflicts: number; hiddenEmpty: number; status: string;
  onBlankClick?: () => void;
}) {
  const [open, setOpen] = useState(false);
  const errors = problems?.filter(p => !p.Severity.startsWith('warn')).length ?? 0;
  const warnings = (problems?.length ?? 0) - errors;
  const problemText = problemsError ? 'Problem check failed'
    : problems === null ? 'Checking problems…'
    : plural(errors, 'Error') + (warnings ? ` · ${plural(warnings, 'Warning')}` : '');
  return (
    <>
      {open && (
        <div className="rv-drawer-body rv-problems-drawer">
          <ProblemsList key={formKey} problems={problems} error={problemsError} />
        </div>
      )}
      <div className="rv-statusbar" role="group" aria-label="Record status">
        <button
          className={`rv-sb-item rv-sb-problems ${errors || problemsError ? 'bad' : ''}`}
          aria-expanded={open}
          onClick={() => setOpen(o => !o)}
          title={open ? 'Hide problems' : 'Show problems'}
        >
          <AlertTriangle size={11} /> {problemText}
          {open ? <ChevronDown size={11} /> : <ChevronUp size={11} />}
        </button>
        <span className="rv-sb-sep">·</span>
        <button className={`rv-sb-item ${blanks ? 'blank' : ''}`} disabled={!blanks} onClick={onBlankClick}>
          {plural(blanks, 'Blank Override')}
        </button>
        <span className="rv-sb-sep">·</span>
        <span className="rv-sb-item">{plural(conflicts, 'Conflict')}</span>
        <span className="rv-sb-sep">·</span>
        <span className="rv-sb-item">{plural(hiddenEmpty, 'Empty Row')} Hidden</span>
        <span className="rv-sb-status" role="status" title={status}>{status}</span>
      </div>
    </>
  );
}
