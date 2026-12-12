import {
  useState, type InputHTMLAttributes, type KeyboardEvent, type TextareaHTMLAttributes, useEffect, useRef,
} from 'react';
import { AlertTriangle, CheckCircle2, Info, XCircle } from 'lucide-react';
import { type FriendlyMessage, friendlyError } from '../friendlyErrors';
import {
  toggleBit, type FlagOption, LOG_ENTRY_FLAG_OPTIONS, STAGE_FLAG_OPTIONS, afterTextEdit, type QuestStage,
  type StageLogEntry, type StageSelection, removeStage, setOutcome, setStageText, hasFlag, journalEntryIndex,
  type StageEdit, addStageAfter, nextStageNumber, buildFlowChart, type QuestObjective, type StageJump,
  OBJECTIVE_FLAG_OPTIONS, duplicateObjectiveWarning, renumberObjective, type QuestAlias, ALIAS_KINDS, type AliasKind,
  PANE_AREAS, type CheckFinding, type CheckSeverity, type CheckResult, PANE_HEADINGS, type CheckPane, useQuestCheck,
  useQuestRecord,
} from './questModel';
import { type ConditionDto, getBackend } from '../../core/backend';
import ConditionsEditor from '../../panels/record/ConditionsEditor';
import HelpTip from '../help/HelpTip';
import { useReadOnly } from '../readOnlyContext';
import { useSpellCheck } from '../spellCheck';
import { errorText } from '../../core/errors';
import { type UndoEntry, useUndoStack } from '../useUndoStack';
import { EditorTabPanel, EditorTabs, type EditorTab } from '../EditorTabs';
import ReadOnlyFieldset from '../ReadOnlyFieldset';
import './FlowChart.css';
import './Quest.css';

type CommitInputProps = Omit<InputHTMLAttributes<HTMLInputElement>, 'value' | 'onChange' | 'onBlur' | 'defaultValue'> & {
  value: string;
  onCommit: (next: string) => void;
};

type CommitTextareaProps = Omit<TextareaHTMLAttributes<HTMLTextAreaElement>, 'value' | 'onChange' | 'onBlur' | 'defaultValue'> & {
  value: string;
  onCommit: (next: string) => void;
};

export function CommitTextarea({ value, onCommit, ...rest }: CommitTextareaProps) {
  const spellCheck = useSpellCheck();
  const [draft, setDraft] = useState(value);
  const [seen, setSeen] = useState(value);
  if (value !== seen) {
    setSeen(value);
    setDraft(value);
  }
  return (
    <textarea spellCheck={spellCheck} {...rest} value={draft} onChange={e => setDraft(e.target.value)}
      onBlur={() => { if (draft !== value) onCommit(draft); }} />
  );
}

export function CommitInput({ value, onCommit, ...rest }: CommitInputProps) {
  const [draft, setDraft] = useState(value);
  const [seen, setSeen] = useState(value);
  if (value !== seen) {
    setSeen(value);
    setDraft(value);
  }
  return (
    <input {...rest} value={draft} onChange={e => setDraft(e.target.value)}
      onBlur={() => { if (draft !== value) onCommit(draft); }}
      onKeyDown={(e: KeyboardEvent<HTMLInputElement>) => { if (e.key === 'Enter') e.currentTarget.blur(); }} />
  );
}

export function FlagChecks({ flags, options, label, onChange }: {
  flags: number; options: readonly FlagOption[]; label: string; onChange: (next: number) => void;
}) {
  return (
    <div className="quest-flags" role="group" aria-label={label}>
      {options.map(option => (
        <label key={option.bit} className="quest-check">
          <input type="checkbox" checked={(flags & option.bit) !== 0}
            onChange={e => onChange(toggleBit(flags, option.bit, e.target.checked))} />
          {option.label}
        </label>
      ))}
    </div>
  );
}

export function ErrorNote({ error }: { error: FriendlyMessage }) {
  return (
    <div className="quest-error" role="alert">
      <p>{error.text}</p>
      {error.details && <p className="quest-details">Details: {error.details}</p>}
    </div>
  );
}

interface StagesPaneProps {
  plugin: string;
  stages: QuestStage[];
  selected: StageSelection | null;
  active: boolean;
  onCommit: (next: QuestStage[], label: string) => void;
}

const withEntry = (stage: QuestStage, entryAt: number, entry: StageLogEntry): QuestStage =>
  ({ ...stage, logEntries: stage.logEntries.map((current, i) => (i === entryAt ? entry : current)) });

export function StagesPane({ plugin, stages, selected, active, onCommit }: StagesPaneProps) {
  const selectedCard = useRef<HTMLDivElement>(null);
  const [edit, setEdit] = useState<{ position: number; entryAt: number; stages: QuestStage[] } | null>(null);
  const editing = edit?.stages === stages ? edit : null;
  const setEditing = (at: { position: number; entryAt: number } | null) => setEdit(at && { ...at, stages });
  const selectedPresent = stages.some(stage => stage.index === selected?.index);
  useEffect(() => {
    if (active) selectedCard.current?.scrollIntoView({ block: 'nearest' });
  }, [selected, selectedPresent, active]);

  const replaceStage = (position: number, next: QuestStage, label: string) =>
    onCommit(stages.map((stage, i) => (i === position ? next : stage)), label);

  const addStage = () => {
    const index = stages.reduce((next, stage) => Math.max(next, stage.index + 1), 0);
    onCommit([...stages, { index, flags: 0, logEntries: [] }].sort((a, b) => a.index - b.index), `Add stage ${index}`);
  };

  const removeStage = (position: number) =>
    onCommit(stages.filter((_, i) => i !== position), `Remove stage ${stages[position].index}`);

  return (
    <section className="quest-pane" aria-labelledby="quest-stages-title">
      <header className="quest-pane-header">
        <h4 id="quest-stages-title" tabIndex={-1}>Stages</h4>
        <HelpTip topicId="quest-stage" />
        <button type="button" className="sidebar-action-btn" onClick={addStage}>Add stage</button>
      </header>
      <div className="quest-row">
        <p className="quest-warning">
          Saving rewrites every stage and log entry on this quest. Conditions stay with their log entry when you save.
          Deleting a log entry also deletes its conditions. Use Conditions on a log entry to edit them.
        </p>
        <HelpTip topicId="quest-stage-log" />
      </div>
      {stages.length === 0 && (
        <div className="editor-empty">This quest has no stages yet. Add one with Add stage to create its first checkpoint.</div>
      )}
      <div className="quest-card-grid">
        {stages.map((stage, position) => (
          <div key={stage.index} ref={stage.index === selected?.index ? selectedCard : undefined}
            className={stage.index === selected?.index ? 'quest-card quest-card-selected' : 'quest-card'}>
            <div className="quest-row">
              <strong>Stage {stage.index}</strong>
              <HelpTip topicId="quest-stage-flags" />
              <button type="button" className="sidebar-action-btn" onClick={() => removeStage(position)}>
                Remove stage {stage.index}
              </button>
            </div>
            <FlagChecks flags={stage.flags} options={STAGE_FLAG_OPTIONS} label={`Stage ${stage.index} flags`}
              onChange={flags => replaceStage(position, { ...stage, flags }, `Change stage ${stage.index} flags`)} />
            {stage.logEntries.length === 0 && (
              <p className="quest-note">This stage has no log entry. The log entry is the journal line the player reads.</p>
            )}
            {stage.logEntries.map((entry, entryAt) => (
              <div key={entryAt} className="quest-entry">
                <div className="quest-row">
                  <span>Log entry {entryAt + 1}</span>
                  <HelpTip topicId="quest-stage-log" />
                </div>
                <CommitTextarea className="quest-text" rows={2} aria-label={`Stage ${stage.index} log entry ${entryAt + 1} text`}
                  value={entry.logText} placeholder="Journal text the player reads"
                  onCommit={logText => replaceStage(position, withEntry(stage, entryAt, { ...afterTextEdit(entry, logText), logText }),
                    `Change stage ${stage.index} log text`)} />
                {entry.textMissing && (
                  <p className="quest-note" role="note">Text not found in the string table. Saving keeps the existing text ID.</p>
                )}
                <CommitInput type="text" aria-label={`Stage ${stage.index} log entry ${entryAt + 1} note`}
                  value={entry.note} placeholder="Note for the Creation Kit (optional)"
                  onCommit={note => replaceStage(position, withEntry(stage, entryAt, { ...entry, note }),
                    `Change stage ${stage.index} note`)} />
                <div className="quest-row">
                  <FlagChecks flags={entry.flags} options={LOG_ENTRY_FLAG_OPTIONS}
                    label={`Stage ${stage.index} log entry ${entryAt + 1} outcome`}
                    onChange={flags => replaceStage(position, withEntry(stage, entryAt, { ...entry, flags }),
                      `Change stage ${stage.index} outcome`)} />
                  <HelpTip topicId="quest-stage-entry-flags" />
                </div>
                {entry.conditionsUnreadable ? (
                  <p className="quest-note" role="note">Conditions could not be read. Saving keeps them.</p>
                ) : (
                  <div className="quest-row">
                    <button type="button" className="sidebar-action-btn" onClick={() => setEditing({ position, entryAt })}>
                      Conditions ({entry.conditions?.length ?? 0})
                    </button>
                  </div>
                )}
                {editing?.position === position && editing.entryAt === entryAt && (
                  <ConditionsEditor plugin={plugin} label={`Stage ${stage.index}, log entry ${entryAt + 1}`}
                    onClose={() => setEditing(null)}
                    draft={{
                      rows: (entry.conditions ?? []) as ConditionDto[],
                      onApply: rows => {
                        setEditing(null);
                        if (JSON.stringify(rows) === JSON.stringify(entry.conditions ?? [])) return;
                        replaceStage(position, withEntry(stage, entryAt, { ...entry, conditions: rows }),
                          `Change stage ${stage.index} conditions`);
                      },
                    }} />
                )}
                <div className="quest-row">
                  <button type="button" className="sidebar-action-btn" onClick={() => replaceStage(position,
                    { ...stage, logEntries: stage.logEntries.filter((_, i) => i !== entryAt) },
                    `Remove log entry from stage ${stage.index}`)}>Remove entry</button>
                </div>
              </div>
            ))}
            <button type="button" className="sidebar-action-btn"
              onClick={() => replaceStage(position, { ...stage, logEntries: [...stage.logEntries, { logText: '', note: '', flags: 0 }] },
                `Add log entry to stage ${stage.index}`)}>
              Add log entry
            </button>
          </div>
        ))}
      </div>
    </section>
  );
}

interface FlowChartPanelProps {
  stage: QuestStage;
  hasObjective: boolean;
  onEdit: (edit: StageEdit, label: string) => void;
  onSelect: (index: number | null) => void;
  onEditInStages: () => void;
}

export function FlowChartPanel({ stage, hasObjective, onEdit, onSelect, onEditInStages }: FlowChartPanelProps) {
  const [confirming, setConfirming] = useState(false);
  const readOnly = useReadOnly();
  const { index } = stage;
  const journal = stage.logEntries[journalEntryIndex(stage)]?.logText ?? '';
  return (
    <aside className="quest-flow-panel" aria-label={`Stage ${index} details`}>
      <div className="quest-row">
        <strong>Stage {index}</strong>
        <button type="button" className="sidebar-action-btn" onClick={onEditInStages}>Edit in Stages</button>
        <button type="button" className="sidebar-action-btn" onClick={() => onSelect(null)}>Close</button>
      </div>
      <CommitTextarea aria-label={`Stage ${index} journal text`} placeholder="Journal text the player reads"
        value={journal} disabled={readOnly}
        onCommit={text => onEdit(current => setStageText(current, index, text), `Change stage ${index} journal text`)} />
      <div className="quest-flags" role="group" aria-label={`Stage ${index} outcome`}>
        {LOG_ENTRY_FLAG_OPTIONS.map(option => (
          <label key={option.bit} className="quest-check">
            <input type="checkbox" checked={hasFlag(stage, option.bit)} disabled={readOnly}
              onChange={e => onEdit(current => setOutcome(current, index, option.bit, e.target.checked),
                `Change stage ${index} outcome`)} />
            {option.label}
          </label>
        ))}
      </div>
      {confirming ? (
        <div className="quest-flow-confirm">
          <p className="quest-note">
            Remove stage {index}? {hasObjective
              ? `Objective ${index} is NOT removed. Remove it in the Objectives pane if you do not need it.`
              : 'No objective has this number, so nothing else changes.'}
          </p>
          <div className="quest-row">
            <button type="button" className="sidebar-action-btn" onClick={() => {
              onEdit(current => removeStage(current, index), `Remove stage ${index}`);
              onSelect(null);
            }}>Yes, remove stage {index}</button>
            <button type="button" autoFocus className="sidebar-action-btn" onClick={() => setConfirming(false)}>
              Keep stage {index}
            </button>
          </div>
        </div>
      ) : (
        <button type="button" className="sidebar-action-btn" disabled={readOnly} onClick={() => setConfirming(true)}>Remove step</button>
      )}
    </aside>
  );
}

interface FlowChartProps {
  stages: QuestStage[];
  objectives: QuestObjective[];
  jumps: StageJump[];
  selected: StageSelection | null;
  onSelect: (index: number | null) => void;
  onEdit: (edit: StageEdit, label: string) => void;
  onEditInStages: (index: number) => void;
}

export function FlowChart({ stages, objectives, jumps, selected, onSelect, onEdit, onEditInStages }: FlowChartProps) {
  const [open, setOpen] = useState(true);
  const readOnly = useReadOnly();
  const chart = buildFlowChart(stages, objectives, jumps);
  const current = stages.find(stage => stage.index === selected?.index);
  const addNext = (after: number) => {
    const added: { index?: number } = {};
    onEdit(latest => {
      added.index = nextStageNumber(latest, after);
      return addStageAfter(latest, after);
    }, `Add stage after ${after}`);
    if (added.index !== undefined) onSelect(added.index);
  };
  return (
    <section className="quest-pane quest-flow" aria-labelledby="quest-flow-title">
      <header className="quest-flow-header">
        <h4 id="quest-flow-title">Flow chart</h4>
        <span className="quest-note">Stages run left to right by number. Click a stage to edit it.</span>
        <button type="button" className="sidebar-action-btn" aria-expanded={open} aria-controls="quest-flow-body"
          onClick={() => setOpen(isOpen => !isOpen)}>{open ? 'Hide chart' : 'Show chart'}</button>
      </header>
      <div id="quest-flow-body" hidden={!open}>
        {open && (
          <>
            {stages.length === 0 ? (
              <div className="editor-empty">No stages yet. Use Add stage in the Stages pane.</div>
            ) : (
              <div className="quest-flow-body">
                <div className="quest-flow-scroll">
                  <div className="quest-flow-canvas" style={{ width: chart.width, height: chart.height }}>
                    <svg className="quest-flow-arrows" width={chart.width} height={chart.height} aria-hidden="true">
                      <defs>
                        <marker id="quest-flow-head" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6"
                          orient="auto">
                          <path className="quest-flow-head" d="M0,0 L10,5 L0,10 z" />
                        </marker>
                      </defs>
                      {chart.arrows.map((arrow, at) => arrow.d ? (
                        <path key={`${at}:${arrow.id}`} className={`quest-flow-arrow quest-flow-arrow-${arrow.kind}`} d={arrow.d}
                          markerEnd="url(#quest-flow-head)">
                          <title>{arrow.title}</title>
                        </path>
                      ) : (
                        <line key={`${at}:${arrow.id}`} className={`quest-flow-arrow quest-flow-arrow-${arrow.kind}`}
                          x1={arrow.x1} y1={arrow.y1} x2={arrow.x2} y2={arrow.y2} markerEnd="url(#quest-flow-head)">
                          <title>{arrow.title}</title>
                        </line>
                      ))}
                    </svg>
                    {chart.boxes.map((box, at) => box.kind === 'stage' ? (
                      <div key={`${at}:${box.id}`} className={`quest-flow-box quest-flow-state-${box.state}`}
                        style={{ left: box.x, top: box.y, width: box.width, height: box.height }}>
                        <button type="button" className="quest-flow-select" aria-pressed={selected?.index === box.stageIndex}
                          onClick={() => onSelect(box.stageIndex)}>
                          <strong className="quest-flow-title">Stage {box.stageIndex}</strong>
                          {box.text && <span className="quest-flow-text">{box.text}</span>}
                          <span className="quest-flow-badges">
                            {box.badges.map(badge => <span key={badge} className="quest-flow-badge">{badge}</span>)}
                          </span>
                        </button>
                        <button type="button" className="sidebar-action-btn quest-flow-add" disabled={readOnly}
                          onClick={() => addNext(box.stageIndex)}>+ next step</button>
                      </div>
                    ) : (
                      <div key={`${at}:${box.id}`} className="quest-flow-end"
                        style={{ left: box.x, top: box.y, width: box.width, height: box.height }}>
                        {box.text}
                      </div>
                    ))}
                  </div>
                </div>
                {current && (
                  <FlowChartPanel key={current.index} stage={current}
                    hasObjective={objectives.some(objective => objective.index === current.index)}
                    onEdit={onEdit} onSelect={onSelect} onEditInStages={() => onEditInStages(current.index)} />
                )}
              </div>
            )}
            <p className="quest-note quest-flow-legend">
              <span className="quest-flow-legend-problem">Red border</span>{': no journal text and no objective. '}
              <span className="quest-flow-legend-ending">Blue border</span>{': ends the quest. Grey: fine. '}
              <span className="quest-flow-legend-jump">Amber arc</span>{': a script function sets another stage.'}
            </p>
          </>
        )}
      </div>
    </section>
  );
}

interface ObjectivesPaneProps {
  objectives: QuestObjective[];
  aliases: QuestAlias[];
  onCommit: (edit: (current: QuestObjective[]) => QuestObjective[], label: string) => void;
}

const aliasLabel = (alias: QuestAlias) => (alias.name ? `${alias.name} (alias ${alias.id})` : `Alias ${alias.id}`);

export function ObjectivesPane({ objectives, aliases, onCommit }: ObjectivesPaneProps) {
  const [refusal, setRefusal] = useState('');
  const warning = refusal || duplicateObjectiveWarning(objectives);

  const tryCommit = (edit: (current: QuestObjective[]) => QuestObjective[], label: string) => {
    const problem = duplicateObjectiveWarning(edit(objectives));
    setRefusal(problem);
    if (problem === '') onCommit(current => {
      const next = edit(current);
      const warning = duplicateObjectiveWarning(next);
      if (warning) setRefusal(warning);
      return warning ? current : next;
    }, label);
  };

  const replace = (position: number, edit: (objective: QuestObjective) => QuestObjective, label: string) =>
    tryCommit(current => current.map((objective, i) => (i === position ? edit(objective) : objective)), label);

  const setNumber = (position: number, objective: QuestObjective, text: string) => {
    const index = text.trim() === '' ? NaN : Number(text);
    if (!Number.isInteger(index) || index < 0 || index > 65535) {
      setRefusal('An objective number must be a whole number from 0 to 65535.');
      return;
    }
    replace(position, current => renumberObjective(current, index), `Change objective ${objective.index} number`);
  };

  const addObjective = () => {
    const index = objectives.reduce((next, objective) => Math.max(next, objective.index + 1), 0);
    tryCommit(current => [...current, { index: current.reduce((next, objective) => Math.max(next, objective.index + 1), 0), flags: 0, displayText: '', targets: [] }], `Add objective ${index}`);
  };

  return (
    <section className="quest-pane" aria-labelledby="quest-objectives-title">
      <header className="quest-pane-header">
        <h4 id="quest-objectives-title" tabIndex={-1}>Objectives</h4>
        <HelpTip topicId="objective" />
        <button type="button" className="sidebar-action-btn" onClick={addObjective}>Add objective</button>
      </header>
      {warning && <p className="quest-warning" role="alert">{warning}</p>}
      {objectives.length === 0 && (
        <div className="editor-empty">This quest has no objectives yet. Add one with Add objective to give the player a goal.</div>
      )}
      <div className="quest-card-grid">
        {objectives.map((objective, position) => (
          <div key={position} className="quest-card">
            <div className="quest-row">
              <span>Number</span>
              <HelpTip topicId="quest-objective-index" />
              <CommitInput type="number" min={0} max={65535} aria-label={`Objective ${objective.index} number`}
                value={String(objective.index)} onCommit={text => setNumber(position, objective, text)} />
              <button type="button" className="sidebar-action-btn" onClick={() => tryCommit(
                current => current.filter((_, i) => i !== position), `Remove objective ${objective.index}`)}>
                Remove objective {objective.index}
              </button>
            </div>
            <div className="quest-row">
              <span>Text the player sees</span>
              <HelpTip topicId="quest-objective-text" />
            </div>
            <CommitTextarea className="quest-text" rows={1} aria-label={`Objective ${objective.index} text`}
              value={objective.displayText}
              onKeyDown={e => {
                if (e.key === 'Enter' && !e.shiftKey && !e.nativeEvent.isComposing) {
                  e.preventDefault();
                  e.currentTarget.blur();
                }
              }}
              onCommit={displayText => replace(position, current => ({ ...afterTextEdit(current, displayText), displayText }),
                `Change objective ${objective.index} text`)} />
            {objective.textMissing && (
              <p className="quest-note" role="note">Text not found in the string table. Saving keeps the existing text ID.</p>
            )}
            <div className="quest-row">
              <FlagChecks flags={objective.flags} options={OBJECTIVE_FLAG_OPTIONS}
                label={`Objective ${objective.index} flags`}
                onChange={flags => replace(position, current => ({ ...current, flags }), `Change objective ${objective.index} flags`)} />
              <HelpTip topicId="quest-objective-flags" />
            </div>
            <div className="quest-row">
              <span>Targets</span>
              <HelpTip topicId="quest-objective-targets" />
            </div>
            {objective.targets.map((target, at) => (
              <div key={at} className="quest-row">
                <select aria-label={`Objective ${objective.index} target ${at + 1} alias`} value={target.alias}
                  onChange={e => { const alias = Number(e.target.value); replace(position, current => ({
                    ...current,
                    targets: current.targets.map((target, i) => (i === at ? { ...target, alias } : target)),
                  }), `Change objective ${objective.index} target`); }}>
                  {aliases.map(alias => <option key={alias.id} value={alias.id}>{aliasLabel(alias)}</option>)}
                  {!aliases.some(alias => alias.id === target.alias) && (
                    <option value={target.alias}>{target.aliasName || `Alias ${target.alias}`}</option>
                  )}
                </select>
                <button type="button" className="sidebar-action-btn" onClick={() => replace(position, current => ({
                  ...current, targets: current.targets.filter((_, i) => i !== at),
                }), `Remove target from objective ${objective.index}`)}>Remove target</button>
              </div>
            ))}
            {aliases.length === 0 ? (
              <p className="quest-note">Add an alias on the Aliases pane first, then choose it as a target.</p>
            ) : (
              <button type="button" className="sidebar-action-btn" onClick={() => replace(position, current => ({
                ...current,
                targets: [...current.targets, { alias: aliases[0].id, aliasName: aliases[0].name, flags: 0 }],
              }), `Add target to objective ${objective.index}`)}>Add target</button>
            )}
          </div>
        ))}
      </div>
    </section>
  );
}

interface AliasesPaneProps {
  plugin: string;
  aliases: QuestAlias[];
  onCommit: (edit: (current: QuestAlias[]) => QuestAlias[], label: string) => void;
}

export function AliasesPane({ plugin, aliases, onCommit }: AliasesPaneProps) {
  const [problem, setProblem] = useState('');
  const [edit, setEdit] = useState<{ at: number; aliases: QuestAlias[] } | null>(null);
  const editingAt = edit?.aliases === aliases ? edit.at : null;
  const setEditingAt = (at: number | null) => setEdit(at === null ? null : { at, aliases });

  const replace = (position: number, edit: (alias: QuestAlias) => QuestAlias, label: string) =>
    onCommit(current => current.map((alias, i) => (i === position ? edit(alias) : alias)), label);

  const addAlias = () => {
    const id = aliases.reduce((next, alias) => Math.max(next, alias.id + 1), 0);
    onCommit(current => [...current, { id: current.reduce((next, alias) => Math.max(next, alias.id + 1), 0), kind: 'reference', name: '', flags: null, collectionEntries: [] }], `Add alias ${id}`);
  };

  const setKind = (position: number, alias: QuestAlias, kind: AliasKind) => {
    if (kind === 'collection' && alias.collectionEntries.length === 0) {
      setProblem('A collection needs at least one entry, and this editor cannot add entries yet. Keep the kind as Reference or Location.');
      return;
    }
    setProblem('');
    replace(position, current => ({ ...current, kind }), `Change alias ${alias.id} kind`);
  };

  const setFlags = (position: number, alias: QuestAlias, text: string) => {
    const flags = text.trim() === '' ? null : Number(text);
    if (flags !== null && (!Number.isInteger(flags) || flags < 0)) {
      setProblem('Alias flags must be a whole number of 0 or more, or empty.');
      return;
    }
    setProblem('');
    replace(position, current => ({ ...current, flags }), `Change alias ${alias.id} flags`);
  };

  return (
    <section className="quest-pane" aria-labelledby="quest-aliases-title">
      <header className="quest-pane-header">
        <h4 id="quest-aliases-title" tabIndex={-1}>Aliases</h4>
        <HelpTip topicId="alias" />
        <button type="button" className="sidebar-action-btn" onClick={addAlias}>Add alias</button>
      </header>
      <div className="quest-row">
        <p className="quest-warning">
          Saving rewrites the whole alias list. Fill rules, keywords and items are kept when you save, but
          this editor cannot show or edit them. Use Conditions on a reference or location alias to edit its conditions.
        </p>
        <HelpTip topicId="quest-alias-fill" />
      </div>
      {problem && <p className="quest-warning" role="alert">{problem}</p>}
      {aliases.length === 0 && (
        <div className="editor-empty">This quest has no aliases yet. Add one with Add alias for an NPC, a door or a place the quest uses.</div>
      )}
      <div className="quest-card-grid">
        {aliases.map((alias, position) => (
          <div key={position} className="quest-card">
            <div className="quest-row">
              <strong>Alias {alias.id}</strong>
              <button type="button" className="sidebar-action-btn"
                onClick={() => onCommit(current => current.filter((_, i) => i !== position), `Remove alias ${alias.id}`)}>
                Remove alias {alias.id}
              </button>
            </div>
            <div className="quest-row">
              <span>Kind</span>
              <HelpTip topicId="quest-alias-kind" />
              <select aria-label={`Alias ${alias.id} kind`} value={alias.kind}
                onChange={e => setKind(position, alias, e.target.value as AliasKind)}>
                {ALIAS_KINDS.map(kind => <option key={kind} value={kind}>{kind}</option>)}
              </select>
            </div>
            <div className="quest-row">
              <span>Name</span>
              <HelpTip topicId="quest-alias-name" />
              <CommitInput type="text" aria-label={`Alias ${alias.id} name`} value={alias.name}
                onCommit={name => replace(position, current => ({ ...current, name }), `Change alias ${alias.id} name`)} />
            </div>
            <div className="quest-row">
              <span>Flags (number)</span>
              <HelpTip topicId="quest-alias-flags" />
              <CommitInput type="number" min={0} aria-label={`Alias ${alias.id} flags`}
                value={alias.flags === null ? '' : String(alias.flags)} placeholder="None"
                onCommit={text => setFlags(position, alias, text)} />
            </div>
            {alias.kind === 'collection' && (
              <p className="quest-note">
                This collection holds {alias.collectionEntries.length} entr{alias.collectionEntries.length === 1 ? 'y' : 'ies'}.
                The editor keeps them as they are.
              </p>
            )}
            {alias.kind !== 'collection' && (alias.conditionsUnreadable ? (
              <p className="quest-note" role="note">Conditions could not be read. Saving keeps them.</p>
            ) : (
              <div className="quest-row">
                <button type="button" className="sidebar-action-btn" onClick={() => setEditingAt(position)}>
                  Conditions ({alias.conditions?.length ?? 0})
                </button>
              </div>
            ))}
            {editingAt === position && alias.kind !== 'collection' && !alias.conditionsUnreadable && (
              <ConditionsEditor plugin={plugin} label={`Alias ${alias.id}`}
                onClose={() => setEditingAt(null)}
                draft={{
                  rows: (alias.conditions ?? []) as ConditionDto[],
                  onApply: rows => {
                    setEditingAt(null);
                    if (JSON.stringify(rows) === JSON.stringify(alias.conditions ?? [])) return;
                    replace(position, current => ({ ...current, conditions: rows }), `Change alias ${alias.id} conditions`);
                  },
                }} />
            )}
          </div>
        ))}
      </div>
    </section>
  );
}

type ActionKind = 'display' | 'complete' | 'stage' | 'code';

interface FragmentAction { kind: ActionKind; value: number; code?: string; kmyQuest?: string; }

const wireAction = (action: FragmentAction) => {
  if (action.kind !== 'code') return { kind: action.kind, value: action.value };
  const kmyQuest = (action.kmyQuest ?? '').trim();
  return kmyQuest ? { kind: 'code', code: action.code ?? '', kmyQuest } : { kind: 'code', code: action.code ?? '' };
};

interface FragmentArgs {
  stage: number;
  entry: number;
  scriptName: string;
  outputDir: string;
  importsDir: string;
  actions: FragmentAction[];
}

interface FragmentsPaneProps {
  plugin: string;
  formKey: string;
  push: (entry: UndoEntry) => void;
  onWritten: (importsDir: string) => void;
}

const ACTION_LABELS: Record<ActionKind, string> = {
  display: 'Show objective number',
  complete: 'Complete objective number',
  stage: 'Set quest to stage',
  code: 'Run Papyrus code',
};

const EMPTY_FORM: FragmentArgs = { stage: 0, entry: 0, scriptName: '', outputDir: '', importsDir: '', actions: [{ kind: 'stage', value: 0 }] };

const keyOf = (args: FragmentArgs) => `${args.stage}:${args.entry}`;

export function FragmentsPane({ plugin, formKey, push, onWritten }: FragmentsPaneProps) {
  const backend = getBackend();
  const [form, setForm] = useState<FragmentArgs>(EMPTY_FORM);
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
    setForm({ ...form, actions: form.actions.map((current, i) => (i === at ? action : current)) });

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
            onChange={e => setForm({ ...form, stage: Number(e.target.value) || 0 })} /></label>
          <label>Log entry <input type="number" min={0} aria-label="Fragment log entry" value={form.entry}
            onChange={e => setForm({ ...form, entry: Number(e.target.value) || 0 })} /></label>
          <HelpTip topicId="quest-stage" />
        </div>
        <div className="quest-row">
          <label>Script name <input type="text" aria-label="Script name" value={form.scriptName}
            onChange={e => setForm({ ...form, scriptName: e.target.value })} /></label>
          <HelpTip topicId="quest-fragment" />
        </div>
        <div className="quest-row">
          <label>Script output folder <input type="text" aria-label="Script output folder" value={form.outputDir}
            onChange={e => setForm({ ...form, outputDir: e.target.value })} /></label>
          <HelpTip topicId="quest-fragment-output" />
        </div>
        <div className="quest-row">
          <label>Imports folder <input type="text" aria-label="Script imports folder" value={form.importsDir}
            onChange={e => setForm({ ...form, importsDir: e.target.value })} /></label>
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
              onClick={() => setForm({ ...form, actions: form.actions.filter((_, i) => i !== at) })}>
              Remove action {at + 1}
            </button>
          </div>
        ))}
        <button type="button" className="sidebar-action-btn"
          onClick={() => setForm({ ...form, actions: [...form.actions, { kind: 'stage', value: 0 }] })}>Add action</button>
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

const plural = (count: number, word: string) => `${count} ${word}${count === 1 ? '' : 's'}`;

export function CheckPanel({ result, running, error, outOfDate, onOpen, onRetry }: CheckPanelProps) {
  if (!result && !running && !error) return null;
  const done = result?.backendDone === true;
  const errors = result?.findings.filter(finding => finding.severity === 'error').length ?? 0;
  const warnings = result?.findings.filter(finding => finding.severity === 'warning').length ?? 0;
  return (
    <section className="quest-check-panel" aria-labelledby="quest-check-title">
      <h4 id="quest-check-title">Check results</h4>
      {running && <p className="quest-note" role="status">Checking this quest...</p>}
      {error && <ErrorNote error={error} />}
      {error && <button type="button" className="sidebar-action-btn" onClick={onRetry}>Retry</button>}
      {result && !running && done && (
        <>
          <p className="quest-check-counts" role="status">
            <span>{plural(errors, 'error')}</span>
            <span>{plural(warnings, 'warning')}</span>
          </p>
          <p className="quest-note">Checked at {result.checkedAt.toLocaleTimeString()}.</p>
        </>
      )}
      {result && !running && !done && <p className="quest-note" role="status">{PARTIAL}</p>}
      {result && !running && outOfDate && <p className="quest-note" role="status">{OUT_OF_DATE}</p>}
      {result && result.findings.length === 0 && !running && done && (
        <p className="quest-check-empty"><CheckCircle2 aria-hidden="true" /> No problems found.</p>
      )}
      {result && result.findings.length > 0 && (
        <ul className="quest-check-list" aria-label="Problems found">
          {result.findings.map((finding, at) => {
            const Icon = ICONS[finding.severity];
            return (
              <li key={at} className={`quest-check-item quest-check-${finding.severity}`}>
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
          })}
        </ul>
      )}
    </section>
  );
}

type QuestTab = 'overview' | CheckPane;

const ID_PREFIX = 'quest';

export function QuestWorkspace({ formKey, plugin }: { formKey: string; plugin: string }) {
  const backend = getBackend();
  const { onKeyDown, scopeRef, push, undo, redo, canUndo, canRedo } = useUndoStack();
  const { snapshot, error, commitStages, editStages, commitObjectives, commitAliases, refreshFragments } = useQuestRecord(plugin, formKey, push);
  const check = useQuestCheck(plugin, formKey, snapshot);
  const readOnly = useReadOnly();
  const whenWritable = (action: () => void) => () => { if (!readOnly) action(); };
  const [selectedStage, setSelectedStage] = useState<StageSelection | null>(null);
  const [tab, setTab] = useState<QuestTab>('overview');
  const pendingFocus = useRef<CheckPane | null>(null);
  const selectStage = (index: number | null) => setSelectedStage(index === null ? null : { index });
  const showStageInStages = (index: number) => {
    setSelectedStage({ index });
    pendingFocus.current = 'stages';
    setTab('stages');
  };
  const openFinding = (finding: CheckFinding) => {
    if (finding.pane === 'stages' && finding.stage !== undefined) showStageInStages(finding.stage);
    else if (finding.pane) {
      pendingFocus.current = finding.pane;
      setTab(finding.pane);
    }
  };
  const onTabChange = (id: string) => {
    pendingFocus.current = null;
    setTab(id as QuestTab);
  };
  const runCheck = () => {
    pendingFocus.current = null;
    setTab('overview');
    check.run();
  };
  useEffect(() => {
    const pane = pendingFocus.current;
    if (pane === null || pane !== tab) return;
    pendingFocus.current = null;
    document.getElementById(PANE_HEADINGS[pane])?.focus();
  }, [tab]);
  const checkReason = !backend ? 'No backend bridge.' : !snapshot ? (error ? 'The quest did not load.' : 'Wait for the quest to load.') : '';
  const findings = check.result?.findings ?? [];
  const tabs: EditorTab[] = [
    { id: 'overview', label: 'Overview', badge: findings.length > 0 ? 'problem' : undefined },
    { id: 'stages', label: 'Stages', count: snapshot?.stages.length },
    { id: 'objectives', label: 'Objectives', count: snapshot?.objectives.length },
    { id: 'aliases', label: 'Aliases', count: snapshot?.aliases.length },
    { id: 'fragments', label: 'Fragments' },
  ];
  return (
    <section ref={scopeRef} tabIndex={-1} className="quest-workspace" onKeyDown={readOnly ? undefined : onKeyDown}>
      <div className="quest-toolbar">
        <span className="quest-current">Editing {formKey}</span>
        <button type="button" className="sidebar-action-btn" disabled={!canUndo && !readOnly} aria-disabled={readOnly}
          onClick={whenWritable(undo)}>Undo</button>
        <button type="button" className="sidebar-action-btn" disabled={!canRedo && !readOnly} aria-disabled={readOnly}
          onClick={whenWritable(redo)}>Redo</button>
        <button type="button" className="sidebar-action-btn" disabled={checkReason !== '' || check.running} onClick={runCheck}
          aria-describedby={checkReason ? 'quest-check-reason' : undefined}>Check this quest</button>
        <HelpTip topicId="quest-check" />
        {checkReason && <span id="quest-check-reason" className="quest-check-reason">{checkReason}</span>}
      </div>
      {error && <ErrorNote error={error} />}
      {snapshot === null && !error && <p className="quest-note">Loading the quest...</p>}
      <EditorTabs tabs={tabs} active={tab} onChange={onTabChange} ariaLabel="Quest sections" idPrefix={ID_PREFIX} />
      <div className="quest-panes">
        <EditorTabPanel id="overview" idPrefix={ID_PREFIX} active={tab === 'overview'}>
          {snapshot && (
            <div className="quest-overview">
              <FlowChart stages={snapshot.stages} objectives={snapshot.objectives} jumps={snapshot.jumps}
                selected={selectedStage} onSelect={selectStage} onEdit={editStages} onEditInStages={showStageInStages} />
              <p className="quest-summary" aria-label="Quest summary">
                <span>{plural(snapshot.stages.length, 'stage')}</span>
                <span>{plural(snapshot.objectives.length, 'objective')}</span>
                <span>{plural(snapshot.aliases.length, 'alias')}</span>
                <span>{check.result ? `${plural(findings.length, 'problem')} found` : 'Not checked yet'}</span>
              </p>
              <CheckPanel result={check.result} running={check.running} error={check.error} outOfDate={check.outOfDate}
                onOpen={openFinding} onRetry={check.run} />
            </div>
          )}
        </EditorTabPanel>
        <EditorTabPanel id="stages" idPrefix={ID_PREFIX} active={tab === 'stages'}>
          {snapshot && (
            <ReadOnlyFieldset>
              <StagesPane plugin={plugin} stages={snapshot.stages} selected={selectedStage} active={tab === 'stages'} onCommit={commitStages} />
            </ReadOnlyFieldset>
          )}
        </EditorTabPanel>
        <EditorTabPanel id="objectives" idPrefix={ID_PREFIX} active={tab === 'objectives'}>
          {snapshot && (
            <ReadOnlyFieldset>
              <ObjectivesPane objectives={snapshot.objectives} aliases={snapshot.aliases} onCommit={commitObjectives} />
            </ReadOnlyFieldset>
          )}
        </EditorTabPanel>
        <EditorTabPanel id="aliases" idPrefix={ID_PREFIX} active={tab === 'aliases'}>
          {snapshot && (
            <ReadOnlyFieldset>
              <AliasesPane plugin={plugin} aliases={snapshot.aliases} onCommit={commitAliases} />
            </ReadOnlyFieldset>
          )}
        </EditorTabPanel>
        <EditorTabPanel id="fragments" idPrefix={ID_PREFIX} active={tab === 'fragments'}>
          <ReadOnlyFieldset>
            <FragmentsPane plugin={plugin} formKey={formKey} push={push} onWritten={refreshFragments} />
          </ReadOnlyFieldset>
        </EditorTabPanel>
      </div>
    </section>
  );
}
