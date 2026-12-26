import {
  useState, type InputHTMLAttributes, type KeyboardEvent, type TextareaHTMLAttributes, useEffect, useRef,
} from 'react';
import {
  toggleBit, type FlagOption, LOG_ENTRY_FLAG_OPTIONS, STAGE_FLAG_OPTIONS, afterTextEdit, type QuestStage,
  type StageLogEntry, type StageSelection, removeStage, setOutcome, setStageText, hasFlag, journalEntryIndex,
  type StageEdit, addStageAfter, nextStageNumber, buildFlowChart, type QuestObjective, type StageJump,
  OBJECTIVE_FLAG_OPTIONS, duplicateObjectiveWarning, renumberObjective, type QuestAlias, ALIAS_KINDS, type AliasKind,
  type CheckFinding, PANE_HEADINGS, type CheckPane, plural,
} from './questModel';
import { type CheckResult, useQuestCheck, useQuestRecord } from './questHooks';
import { type ConditionDto, getBackend } from '../../core/backend';
import { useFo4SchemaVersion } from '../../core/fo4Schema';
import ConditionsEditor from '../../panels/record/ConditionsEditor';
import HelpTip from '../help/HelpTip';
import { useReadOnly } from '../readOnlyContext';
import { useSpellCheck } from '../spellCheck';
import { useUndoStack } from '../useUndoStack';
import { EditorTabPanel, EditorTabs, type EditorTab } from '../EditorTabs';
import ReadOnlyFieldset from '../ReadOnlyFieldset';
import './FlowChart.css';
import './Quest.css';

import { CheckPanel, ErrorNote, FragmentsPane } from './QuestPanels';
import { QuestDialoguePane, QuestPropertiesPane } from './QuestScriptsPane';
import type { FragmentArgs } from './questModel';
export { CheckPanel, ErrorNote, FragmentsPane };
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
  useFo4SchemaVersion();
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


interface StagesPaneProps {
  plugin: string;
  stages: QuestStage[];
  selected: StageSelection | null;
  active: boolean;
  onCommit: (edit: StageEdit, label: string) => void;
}

const withEntry = (stage: QuestStage, entryAt: number, change: (entry: StageLogEntry) => StageLogEntry): QuestStage =>
  ({ ...stage, logEntries: stage.logEntries.map((current, i) => (i === entryAt ? change(current) : current)) });

const StagesHeader = ({ onAdd }: { onAdd: () => void }) => (
  <>
    <header className="quest-pane-header">
      <h4 id="quest-stages-title" tabIndex={-1}>Stages</h4>
      <HelpTip topicId="quest-stage" />
      <button type="button" className="sidebar-action-btn" onClick={onAdd}>Add stage</button>
    </header>
    <div className="quest-row">
      <p className="quest-warning">
        Saving rewrites every stage and log entry on this quest. Conditions stay with their log entry when you save.
        Deleting a log entry also deletes its conditions. Use Conditions on a log entry to edit them.
      </p>
      <HelpTip topicId="quest-stage-log" />
    </div>
  </>
);

export function StagesPane({ plugin, stages, selected, active, onCommit }: StagesPaneProps) {
  const selectedCard = useRef<HTMLDivElement>(null);
  const [edit, setEdit] = useState<{ position: number; entryAt: number; stages: QuestStage[] } | null>(null);
  const editing = edit?.stages === stages ? edit : null;
  const setEditing = (at: { position: number; entryAt: number } | null) => setEdit(at && { ...at, stages });
  const selectedPresent = stages.some(stage => stage.index === selected?.index);
  useEffect(() => {
    if (active) selectedCard.current?.scrollIntoView({ block: 'nearest' });
  }, [selected, selectedPresent, active]);

  const replaceStage = (index: number, change: (stage: QuestStage) => QuestStage, label: string) =>
    onCommit(current => current.map(stage => (stage.index === index ? change(stage) : stage)), label);

  const addStage = () => {
    const nextIndex = (list: QuestStage[]) => list.reduce((next, stage) => Math.max(next, stage.index + 1), 0);
    onCommit(current => [...current, { index: nextIndex(current), flags: 0, logEntries: [] }]
      .sort((a, b) => a.index - b.index), `Add stage ${nextIndex(stages)}`);
  };

  const removeStage = (index: number) => onCommit(current => current.filter(stage => stage.index !== index), `Remove stage ${index}`);

  return (
    <section className="quest-pane" aria-labelledby="quest-stages-title">
      <StagesHeader onAdd={addStage} />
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
              <button type="button" className="sidebar-action-btn" onClick={() => removeStage(stage.index)}>
                Remove stage {stage.index}
              </button>
            </div>
            <FlagChecks flags={stage.flags} options={STAGE_FLAG_OPTIONS} label={`Stage ${stage.index} flags`}
              onChange={flags => replaceStage(stage.index, latest => ({ ...latest, flags }), `Change stage ${stage.index} flags`)} />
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
                  onCommit={logText => replaceStage(stage.index,
                    latest => withEntry(latest, entryAt, old => ({ ...afterTextEdit(old, logText), logText })),
                    `Change stage ${stage.index} log text`)} />
                {entry.textMissing && (
                  <p className="quest-note" role="note">Text not found in the string table. Saving keeps the existing text ID.</p>
                )}
                <CommitInput type="text" aria-label={`Stage ${stage.index} log entry ${entryAt + 1} note`}
                  value={entry.note} placeholder="Note for the Creation Kit (optional)"
                  onCommit={note => replaceStage(stage.index, latest => withEntry(latest, entryAt, old => ({ ...old, note })),
                    `Change stage ${stage.index} note`)} />
                <div className="quest-row">
                  <FlagChecks flags={entry.flags} options={LOG_ENTRY_FLAG_OPTIONS}
                    label={`Stage ${stage.index} log entry ${entryAt + 1} outcome`}
                    onChange={flags => replaceStage(stage.index, latest => withEntry(latest, entryAt, old => ({ ...old, flags })),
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
                        replaceStage(stage.index, latest => withEntry(latest, entryAt, old => ({ ...old, conditions: rows })),
                          `Change stage ${stage.index} conditions`);
                      },
                    }} />
                )}
                <div className="quest-row">
                  <button type="button" className="sidebar-action-btn"
                    onClick={() => replaceStage(stage.index,
                    latest => ({ ...latest, logEntries: latest.logEntries.filter((_, i) => i !== entryAt) }),
                    `Remove log entry from stage ${stage.index}`)}>Remove entry</button>
                </div>
              </div>
            ))}
            <button type="button" className="sidebar-action-btn"
              onClick={() => replaceStage(stage.index,
                latest => ({ ...latest, logEntries: [...latest.logEntries, { logText: '', note: '', flags: 0 }] }),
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
  const addNext = (after: number) => onEdit(latest => {
    onSelect(nextStageNumber(latest, after));
    return addStageAfter(latest, after);
  }, `Add stage after ${after}`);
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

function AliasConditions({ plugin, alias, editing, onEdit, onApply }: {
  plugin: string;
  alias: QuestAlias;
  editing: boolean;
  onEdit: (open: boolean) => void;
  onApply: (rows: ConditionDto[]) => void;
}) {
  if (alias.conditionsUnreadable) {
    return <p className="quest-note" role="note">Conditions could not be read. Saving keeps them.</p>;
  }
  return (
    <>
      <div className="quest-row">
        <button type="button" className="sidebar-action-btn" onClick={() => onEdit(true)}>
          Conditions ({alias.conditions?.length ?? 0})
        </button>
      </div>
      {editing && (
        <ConditionsEditor plugin={plugin} label={`Alias ${alias.id}`}
          onClose={() => onEdit(false)}
          draft={{
            rows: (alias.conditions ?? []) as ConditionDto[],
            onApply: rows => {
              onEdit(false);
              if (JSON.stringify(rows) === JSON.stringify(alias.conditions ?? [])) return;
              onApply(rows);
            },
          }} />
      )}
    </>
  );
}

export function AliasesPane({ plugin, aliases, onCommit }: AliasesPaneProps) {
  useFo4SchemaVersion();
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
    const cleared = alias.kind === 'collection' && alias.flags !== null ? 0 : null;
    const flags = text.trim() === '' ? cleared : Number(text);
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
            {alias.kind !== 'collection' && (
              <AliasConditions plugin={plugin} alias={alias} editing={editingAt === position}
                onEdit={open => setEditingAt(open ? position : null)}
                onApply={rows => replace(position, current => ({ ...current, conditions: rows }), `Change alias ${alias.id} conditions`)} />
            )}
          </div>
        ))}
      </div>
    </section>
  );
}


type QuestTab = 'overview' | CheckPane | 'properties' | 'dialogue';

const ID_PREFIX = 'quest';

function QuestToolbar({ formKey, history, readOnly, checkReason, checking, onCheck }: {
  formKey: string;
  history: Pick<ReturnType<typeof useUndoStack>, 'undo' | 'redo' | 'canUndo' | 'canRedo'>;
  readOnly: boolean;
  checkReason: string;
  checking: boolean;
  onCheck: () => void;
}) {
  const { undo, redo, canUndo, canRedo } = history;
  const whenWritable = (action: () => void) => () => { if (!readOnly) action(); };
  return (
    <div className="quest-toolbar">
      <span className="quest-current">Editing {formKey}</span>
      <button type="button" className="sidebar-action-btn" disabled={!canUndo && !readOnly} aria-disabled={readOnly}
        onClick={whenWritable(undo)}>Undo</button>
      <button type="button" className="sidebar-action-btn" disabled={!canRedo && !readOnly} aria-disabled={readOnly}
        onClick={whenWritable(redo)}>Redo</button>
      <button type="button" className="sidebar-action-btn" disabled={checkReason !== '' || checking} onClick={onCheck}
        aria-describedby={checkReason ? 'quest-check-reason' : undefined}>Check this quest</button>
      <HelpTip topicId="quest-check" />
      {checkReason && <span id="quest-check-reason" className="quest-check-reason">{checkReason}</span>}
    </div>
  );
}

function checkBlocked(hasBackend: boolean, loaded: boolean, failed: boolean): string {
  if (!hasBackend) return 'No backend bridge.';
  if (loaded) return '';
  return failed ? 'The quest did not load.' : 'Wait for the quest to load.';
}

function checkSummary(result: CheckResult | null, count: number): string {
  if (!result) return 'Not checked yet';
  return count === 0 && !result.backendDone ? 'Check not finished' : `${plural(count, 'problem')} found`;
}

export function QuestWorkspace({ formKey, plugin, fragmentForm, onFragmentFormChange, onOpenScript }: {
  formKey: string; plugin: string; fragmentForm: FragmentArgs; onFragmentFormChange: (form: FragmentArgs) => void;
  onOpenScript?: (script: string) => void;
}) {
  const backend = getBackend();
  const { push, reset, undo, redo, canUndo, canRedo, scopeRef, onKeyDown } = useUndoStack();
  const { snapshot, error, editStages, commitObjectives, commitAliases, refreshFragments } = useQuestRecord(plugin, formKey, push, reset);
  const check = useQuestCheck(plugin, formKey, snapshot);
  const readOnly = useReadOnly();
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
  const checkReason = checkBlocked(Boolean(backend), Boolean(snapshot), Boolean(error));
  const findings = check.result?.findings ?? [];
  const tabs: EditorTab[] = [
    { id: 'overview', label: 'Overview', badge: findings.length > 0 ? 'problem' : undefined },
    { id: 'stages', label: 'Stages', count: snapshot?.stages.length },
    { id: 'objectives', label: 'Objectives', count: snapshot?.objectives.length },
    { id: 'aliases', label: 'Aliases', count: snapshot?.aliases.length },
    { id: 'fragments', label: 'Fragments' },
    { id: 'properties', label: 'Properties' },
    { id: 'dialogue', label: 'Dialogue' },
  ];
  return (
    <section ref={scopeRef} tabIndex={-1} className="quest-workspace" onKeyDown={readOnly ? undefined : onKeyDown}>
      <QuestToolbar formKey={formKey} history={{ undo, redo, canUndo, canRedo }} readOnly={readOnly} checkReason={checkReason}
        checking={check.running} onCheck={runCheck} />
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
                <span>{checkSummary(check.result, findings.length)}</span>
              </p>
              <CheckPanel result={check.result} running={check.running} error={check.error} outOfDate={check.outOfDate}
                onOpen={openFinding} onRetry={check.run} />
            </div>
          )}
        </EditorTabPanel>
        <EditorTabPanel id="stages" idPrefix={ID_PREFIX} active={tab === 'stages'}>
          {snapshot && (
            <ReadOnlyFieldset>
              <StagesPane plugin={plugin} stages={snapshot.stages} selected={selectedStage} active={tab === 'stages'} onCommit={editStages} />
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
            <FragmentsPane plugin={plugin} formKey={formKey} form={fragmentForm} onFormChange={onFragmentFormChange}
              push={push} onWritten={refreshFragments} />
          </ReadOnlyFieldset>
        </EditorTabPanel>
        <EditorTabPanel id="properties" idPrefix={ID_PREFIX} active={tab === 'properties'}>
          {tab === 'properties' && <QuestPropertiesPane formKey={formKey} onOpenScript={onOpenScript} />}
        </EditorTabPanel>
        <EditorTabPanel id="dialogue" idPrefix={ID_PREFIX} active={tab === 'dialogue'}>
          {tab === 'dialogue' && <QuestDialoguePane formKey={formKey} />}
        </EditorTabPanel>
      </div>
    </section>
  );
}
