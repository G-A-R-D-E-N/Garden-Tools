import { useRef, useState } from 'react';
import { AlertTriangle, CheckCircle2, Info, XCircle } from 'lucide-react';
import { type FriendlyMessage, friendlyError } from '../friendlyErrors';
import {
  PANE_AREAS,
  plural,
  wireAction,
  type ActionKind,
  type FragmentAction,
  type FragmentArgs,
  type CheckFinding,
  type CheckSeverity,
} from './questModel';
import type { CheckResult } from './questHooks';
import { getBackend } from '../../core/backend';
import HelpTip from '../help/HelpTip';
import { errorText } from '../../core/errors';
import type { UndoEntry } from '../useUndoStack';

export function ErrorNote({ error }: { error: FriendlyMessage }) {
  return (
    <div className="quest-error" role="alert">
      <p>{error.text}</p>
      {error.details && <p className="quest-details">Details: {error.details}</p>}
    </div>
  );
}

interface FragmentsPaneProps {
  plugin: string;
  formKey: string;
  form: FragmentArgs;
  onFormChange: (form: FragmentArgs) => void;
  push: (entry: UndoEntry) => void;
  onWritten: (importsDir: string) => void;
}

const ACTION_LABELS: Record<ActionKind, string> = {
  display: 'Show objective number',
  complete: 'Complete objective number',
  stage: 'Set quest to stage',
  code: 'Run Papyrus code',
};

const keyOf = (args: FragmentArgs) => `${args.stage}:${args.entry}`;

export function FragmentsPane({ plugin, formKey, form, onFormChange, push, onWritten }: FragmentsPaneProps) {
  const backend = getBackend();
  const [result, setResult] = useState('');
  const [error, setError] = useState<FriendlyMessage | null>(null);
  const written = useRef(new Map<string, FragmentArgs>());

  const apply = (args: FragmentArgs, onDone?: () => void) => {
    if (!backend) return;
    setError(null);
    backend.SetQuestFragment(plugin, formKey, args.stage, args.entry, args.scriptName,
      args.outputDir, args.importsDir, JSON.stringify(args.actions.map(wireAction))).then(raw => {
      written.current.set(keyOf(args), args);
      setResult(typeof raw === 'string'
        ? raw
        : `Wrote function ${raw.function} in script ${raw.script}. Save the plugin to keep the change.`);
      onWritten(args.importsDir);
      onDone?.();
    }, (e: unknown) => setError(friendlyError(errorText(e))));
  };

  const submit = () => {
    const previous = written.current.get(keyOf(form));
    apply(form, () => {
      if (previous) push({
        label: `Script function for stage ${form.stage} log entry ${form.entry}`,
        undo: () => apply(previous),
        redo: () => apply(form),
      });
    });
  };

  const setAction = (at: number, action: FragmentAction) =>
    onFormChange({ ...form, actions: form.actions.map((current, i) => (i === at ? action : current)) });

  const ready = form.scriptName.trim() !== '' && form.outputDir.trim() !== '' && form.importsDir.trim() !== ''
    && form.actions.length > 0 && form.actions.every(action => action.kind !== 'code' || (action.code ?? '').trim() !== '');

  return (
    <section className="quest-pane" aria-labelledby="quest-fragments-title">
      <header className="quest-pane-header">
        <h4 id="quest-fragments-title" tabIndex={-1}>Fragments</h4>
        <HelpTip topicId="quest-fragment" />
      </header>
      <p className="quest-note">
        Pick the stage and log entry that should run a script function. Each action is one line of the function, or
        a block of your own Papyrus code. The editor checks and compiles the script, then writes a .psc source file
        and a .pex file into the output folder. The source is not read back from the plugin, so this form starts empty.
        Undo works after a second write to the same stage and log entry.
      </p>
      <div className="quest-card">
        <div className="quest-row">
          <label>Stage <input type="number" min={0} max={65535} aria-label="Fragment stage" value={form.stage}
            onChange={e => onFormChange({ ...form, stage: Number(e.target.value) || 0 })} /></label>
          <label>Log entry <input type="number" min={0} aria-label="Fragment log entry" value={form.entry}
            onChange={e => onFormChange({ ...form, entry: Number(e.target.value) || 0 })} /></label>
          <HelpTip topicId="quest-stage" />
        </div>
        <div className="quest-row">
          <label>Script name <input type="text" aria-label="Script name" value={form.scriptName}
            onChange={e => onFormChange({ ...form, scriptName: e.target.value })} /></label>
          <HelpTip topicId="quest-fragment" />
        </div>
        <div className="quest-row">
          <label>Script output folder <input type="text" aria-label="Script output folder" value={form.outputDir}
            onChange={e => onFormChange({ ...form, outputDir: e.target.value })} /></label>
          <HelpTip topicId="quest-fragment-output" />
        </div>
        <div className="quest-row">
          <label>Imports folder <input type="text" aria-label="Script imports folder" value={form.importsDir}
            onChange={e => onFormChange({ ...form, importsDir: e.target.value })} /></label>
          <HelpTip topicId="quest-fragment-output" />
        </div>
        {form.actions.map((action, at) => (
          <div key={at} className="quest-row">
            <select aria-label={`Action ${at + 1} kind`} value={action.kind}
              onChange={e => setAction(at, { ...action, kind: e.target.value as ActionKind })}>
              {(Object.keys(ACTION_LABELS) as ActionKind[]).map(kind => <option key={kind} value={kind}>{ACTION_LABELS[kind]}</option>)}
            </select>
            {action.kind === 'code' ? (
              <>
                <textarea aria-label={`Action ${at + 1} code`} rows={6} spellCheck={false} value={action.code ?? ''}
                  onChange={e => setAction(at, { ...action, code: e.target.value })} />
                <label>kmyQuest type <input type="text" aria-label={`Action ${at + 1} kmyQuest type`}
                  value={action.kmyQuest ?? ''} placeholder="Leave empty if the code does not use kmyQuest"
                  onChange={e => setAction(at, { ...action, kmyQuest: e.target.value })} /></label>
              </>
            ) : (
              <input type="number" min={0} max={65535} aria-label={`Action ${at + 1} number`} value={action.value}
                onChange={e => setAction(at, { ...action, value: Number(e.target.value) || 0 })} />
            )}
            <HelpTip topicId="quest-fragment-action" />
            <button type="button" className="sidebar-action-btn"
              onClick={() => onFormChange({ ...form, actions: form.actions.filter((_, i) => i !== at) })}>
              Remove action {at + 1}
            </button>
          </div>
        ))}
        <button type="button" className="sidebar-action-btn"
          onClick={() => onFormChange({ ...form, actions: [...form.actions, { kind: 'stage', value: 0 }] })}>Add action</button>
        <button type="button" className="sidebar-action-btn" disabled={!backend || !ready} onClick={submit}>
          Write script function
        </button>
      </div>
      {result && <p className="quest-note" role="status">{result}</p>}
      {error && <ErrorNote error={error} />}
    </section>
  );
}

interface CheckPanelProps {
  result: CheckResult | null;
  running: boolean;
  error: FriendlyMessage | null;
  outOfDate: boolean;
  onOpen: (finding: CheckFinding) => void;
  onRetry: () => void;
}

const ICONS = { error: XCircle, warning: AlertTriangle, info: Info } as const;
const LABELS: Record<CheckSeverity, string> = { error: 'Error', warning: 'Warning', info: 'Info' };
const OUT_OF_DATE = 'This list is out of date. Check this quest again.';
const PARTIAL = 'The game record check did not finish, so this list shows only the checks this editor runs itself.';

function CheckSummary({ result, outOfDate }: { result: CheckResult; outOfDate: boolean }) {
  const done = result.backendDone === true;
  const errors = result.findings.filter(finding => finding.severity === 'error').length;
  const warnings = result.findings.filter(finding => finding.severity === 'warning').length;
  return (
    <>
      {done ? (
        <>
          <p className="quest-check-counts" role="status">
            <span>{plural(errors, 'error')}</span>
            <span>{plural(warnings, 'warning')}</span>
          </p>
          <p className="quest-note">Checked at {result.checkedAt.toLocaleTimeString()}.</p>
        </>
      ) : <p className="quest-note" role="status">{PARTIAL}</p>}
      {outOfDate && <p className="quest-note" role="status">{OUT_OF_DATE}</p>}
      {result.findings.length === 0 && done && (
        <p className="quest-check-empty"><CheckCircle2 aria-hidden="true" /> No problems found.</p>
      )}
    </>
  );
}

function CheckFindingItem({ finding, onOpen }: { finding: CheckFinding; onOpen: CheckPanelProps['onOpen'] }) {
  const Icon = ICONS[finding.severity];
  return (
    <li className={`quest-check-item quest-check-${finding.severity}`}>
      <p className="quest-check-severity"><Icon aria-hidden="true" /> {LABELS[finding.severity]}</p>
      <p className="quest-check-text">{finding.message}</p>
      <p className="quest-check-area">{finding.area}</p>
      {finding.record && <p className="quest-check-record"><code>{finding.record}</code></p>}
      {finding.detail && (
        <details className="quest-check-details">
          <summary>Technical detail</summary>
          <pre>{finding.detail}</pre>
        </details>
      )}
      {finding.pane && (
        <button type="button" className="sidebar-action-btn" onClick={() => onOpen(finding)}>
          {finding.pane === 'stages' && finding.stage !== undefined
            ? `Show stage ${finding.stage}`
            : `Show the ${PANE_AREAS[finding.pane].toLowerCase()} pane`}
        </button>
      )}
    </li>
  );
}

export function CheckPanel({ result, running, error, outOfDate, onOpen, onRetry }: CheckPanelProps) {
  if (!result && !running && !error) return null;
  return (
    <section className="quest-check-panel" aria-labelledby="quest-check-title">
      <h4 id="quest-check-title">Check results</h4>
      {running && <p className="quest-note" role="status">Checking this quest...</p>}
      {error && <ErrorNote error={error} />}
      {error && <button type="button" className="sidebar-action-btn" onClick={onRetry}>Retry</button>}
      {result && !running && <CheckSummary result={result} outOfDate={outOfDate} />}
      {result && result.findings.length > 0 && (
        <ul className="quest-check-list" aria-label="Problems found">
          {result.findings.map((finding, at) => <CheckFindingItem key={at} finding={finding} onOpen={onOpen} />)}
        </ul>
      )}
    </section>
  );
}
