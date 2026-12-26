import { Plus, Trash2 } from 'lucide-react';
import type { DestructibleActions } from './destructibleActions';
import { EMPTY_VALUES, STAGE_FIELDS, type GroupDraft, type GroupView } from './useDestructibleGroup';

const OPTIONAL_MEMBERS = ['DSTA', 'DMDL', 'DMDT', 'DMDC', 'DMDS'];

interface HeaderProps { header: NonNullable<GroupView['header']>; draft: GroupDraft; busy: boolean; onApply: () => unknown }

export function DestructibleHeader({ header, draft, busy, onApply }: HeaderProps) {
  return (
    <>
      <div className="dest-header">
        health {header.health} · stages {header.stageCount} · flags {header.flags}
      </div>
      <div className="dest-open">
        <label className="dest-value">health
          <input className="dest-input dest-input-sm" value={draft.health}
            onChange={event => draft.setHealth(event.target.value)} />
        </label>
        <label className="dest-value">flags
          <input className="dest-input dest-input-sm" value={draft.flags}
            onChange={event => draft.setFlags(event.target.value)} />
        </label>
        <button className="dest-btn" disabled={busy || !draft.health.trim() || !draft.flags.trim()} onClick={onApply}>Apply header</button>
      </div>
    </>
  );
}

interface ResistanceProps {
  resistances: NonNullable<GroupView['resistances']>;
  draft: GroupDraft;
  busy: boolean;
  onApply: (index: number) => Promise<void>;
}

export function DestructibleResistances({ resistances, draft, busy, onApply }: ResistanceProps) {
  return (
    <div className="dest-resistances">
      {resistances.map((_, index) => (
        <label key={index} className="dest-resistance">
          <input className="dest-input dest-input-sm" aria-label={`resistance ${index + 1} damage type`}
            placeholder="damage type"
            value={draft.resistanceLinks[index] ?? ''}
            onChange={event => draft.setResistanceLinks(prev => prev.map((link, at) => at === index ? event.target.value : link))} />
          <input className="dest-input dest-input-sm" aria-label={`resistance ${index + 1}`}
            value={draft.resistanceValues[index] ?? ''}
            onChange={event => draft.setResistanceValues(prev => prev.map((value, at) => at === index ? event.target.value : value))} />
          <button className="dest-btn" disabled={busy} onClick={() => { void onApply(index); }}>
            Apply resistance
          </button>
        </label>
      ))}
    </div>
  );
}

interface StagesProps {
  stages: NonNullable<GroupView['stages']>;
  draft: GroupDraft;
  busy: boolean;
  pick: { member: string; setMember: (member: string) => void };
  actions: DestructibleActions;
}

export function DestructibleStages({ stages, draft, busy, pick, actions }: StagesProps) {
  const { member, setMember } = pick;
  const setStageField = (index: number, key: string, value: string) =>
    draft.setStageValues(prev => ({ ...prev, [index]: { ...(prev[index] ?? EMPTY_VALUES), [key]: value } }));
  return (
    <>
      <div className="dest-stages-head">
        <span>Stages</span>
        <button className="dest-btn" disabled={busy} onClick={actions.insertStage}><Plus size={14} /> Add stage</button>
        <select className="dest-select" value={member} onChange={event => setMember(event.target.value)}>
          {OPTIONAL_MEMBERS.map(signatureName => <option key={signatureName} value={signatureName}>{signatureName}</option>)}
        </select>
      </div>
      {stages.map((stage, index) => (
        <div key={index} className="dest-stage">
          <div className="dest-stage-head">
            <span>Stage {index + 1} · {stage.members.length} member{stage.members.length === 1 ? '' : 's'}</span>
            <button className="dest-btn" disabled={busy} onClick={() => actions.insertMember(index)}>Add {member}</button>
            <button className="dest-btn" disabled={busy} onClick={() => actions.removeStage(index)} title="Remove stage">
              <Trash2 size={14} /> Remove
            </button>
          </div>
          <div className="dest-values">
            {STAGE_FIELDS.map(field => (
              <label key={field.key} className="dest-value">{field.label}
                <input className="dest-input dest-input-sm" aria-label={`stage ${index + 1} ${field.label}`}
                  value={draft.stageValues[index]?.[field.key] ?? ''}
                  onChange={event => setStageField(index, field.key, event.target.value)} />
              </label>
            ))}
            <button className="dest-btn" disabled={busy} onClick={() => { void actions.applyStage(index); }}>
              Apply values
            </button>
          </div>
          {stage.members.map(row => (
            <div key={row.signature} className="dest-member">
              <span className="dest-sig">{row.signature}</span>
              <span className="dest-size">{row.size} bytes</span>
              <span className="dest-hex">{row.hex.slice(0, 48)}</span>
              <button className="dest-btn" disabled={busy}
                onClick={() => actions.removeMember(index, row.signature)} title={`Remove ${row.signature}`}>
                <Trash2 size={12} />
              </button>
            </div>
          ))}
        </div>
      ))}
    </>
  );
}
