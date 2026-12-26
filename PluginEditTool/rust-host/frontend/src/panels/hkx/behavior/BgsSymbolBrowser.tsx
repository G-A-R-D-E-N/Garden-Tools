import { useMemo, useState } from 'react';
import { Plus, Trash2 } from 'lucide-react';
import type { HkxAuthoringModel, HkxBehaviorEdit } from './behaviorAuthoringClient';

const VARIABLE_TYPES = ['bool', 'int8', 'int16', 'int32', 'real'];

// Invariant: a draft belongs to one symbol, so it is keyed by index and current name; a renumber leaves it unmatched.
const draftKey = (s: { index: number; name: string }) => `${s.index}:${s.name}`;
const dropDraft = (drafts: Record<string, string>, key: string) => {
  const next = { ...drafts };
  delete next[key];
  return next;
};

export interface BgsSymbolBrowserProps {
  model: HkxAuthoringModel | null;
  onQueueEdit: (edit: HkxBehaviorEdit) => void;
  disabled: boolean;
}

function useSymbolDraft() {
  const [draft, setDraft] = useState<{ query: string; name: string; renames: Record<string, string> }>({ query: '', name: '', renames: {} });
  const patch = (change: Partial<typeof draft>) => setDraft(d => ({ ...d, ...change }));
  const rename = (update: (renames: Record<string, string>) => Record<string, string>) =>
    setDraft(d => ({ ...d, renames: update(d.renames) }));
  return { draft, patch, rename };
}

type PaneProps = ReturnType<typeof useSymbolDraft> & {
  model: HkxAuthoringModel;
  onQueueEdit: (edit: HkxBehaviorEdit) => void;
  disabled: boolean;
};

const matching = <T extends { name: string }>(symbols: T[], query: string) => {
  const q = query.trim().toLowerCase();
  return symbols
    .map((s, index) => ({ ...s, index }))
    .filter(s => !q || s.name.toLowerCase().includes(q) || String(s.index) === q);
};

function VariablesPane({ model, onQueueEdit, disabled, draft, patch, rename, type, onType }: PaneProps & {
  type: number; onType: (type: number) => void;
}) {
  const filteredVars = useMemo(() => matching(model.variables, draft.query), [model, draft.query]);
  return (
    <section className="bgs-symbols-pane" aria-label="Graph variables">
      <div className="bgs-section-title">Variables ({model.variables.length})</div>
      <input
        className="bgs-filter-input"
        aria-label="Filter graph variables"
        value={draft.query}
        onChange={e => patch({ query: e.target.value })}
        placeholder="Search variables by name or index…"
      />
      <div className="bgs-topbar" style={{ padding: 6 }}>
        <input
          className="bgs-filter-input"
          aria-label="Add variable name"
          value={draft.name}
          onChange={e => patch({ name: e.target.value })}
          placeholder="New variable name"
        />
        <select
          aria-label="Add variable type"
          value={type}
          onChange={e => onType(Number(e.target.value))}
        >
          {VARIABLE_TYPES.map((t, i) => <option key={t} value={i}>{t}</option>)}
        </select>
        <button
          className="sidebar-action-btn"
          disabled={disabled || !draft.name.trim()}
          onClick={() => {
            onQueueEdit({ kind: 'add_variable', name: draft.name.trim(), flags: type });
            patch({ name: '' });
          }}
        >
          <Plus size={12} /> Add
        </button>
      </div>
      <div className="bgs-symbols-list">
        {filteredVars.map(v => (
          <div key={v.index} className="bgs-symbol-row">
            <span className="bgs-symbol-idx">#{v.index}</span>
            <input
              style={{ flex: 1 }}
              aria-label={`Variable ${v.index} name`}
              value={draft.renames[draftKey(v)] ?? v.name}
              onChange={e => rename(r => ({ ...r, [draftKey(v)]: e.target.value }))}
              onBlur={e => {
                const val = e.target.value.trim();
                if (val && val !== v.name) onQueueEdit({ kind: 'rename_variable', index: v.index, name: val });
                rename(r => dropDraft(r, draftKey(v)));
              }}
            />
            <span className="bgs-pill">{VARIABLE_TYPES[v.type] ?? `t${v.type}`}</span>
            <button
              className="sidebar-action-btn"
              disabled={disabled}
              title="Delete variable and renumber higher indices"
              aria-label={`Delete variable ${v.index}`}
              onClick={() => onQueueEdit({ kind: 'remove_variable', index: v.index })}
            >
              <Trash2 size={12} />
            </button>
          </div>
        ))}
      </div>
    </section>
  );
}

function EventsPane({ model, onQueueEdit, disabled, draft, patch, rename }: PaneProps) {
  const filteredEvts = useMemo(() => matching(model.events, draft.query), [model, draft.query]);
  return (
    <section className="bgs-symbols-pane" aria-label="Graph events">
      <div className="bgs-section-title">Events ({model.events.length})</div>
      <input
        className="bgs-filter-input"
        aria-label="Filter graph events"
        value={draft.query}
        onChange={e => patch({ query: e.target.value })}
        placeholder="Search events by name or index…"
      />
      <div className="bgs-topbar" style={{ padding: 6 }}>
        <input
          className="bgs-filter-input"
          aria-label="Add event name"
          value={draft.name}
          onChange={e => patch({ name: e.target.value })}
          placeholder="New event name"
        />
        <button
          className="sidebar-action-btn"
          disabled={disabled || !draft.name.trim()}
          onClick={() => {
            onQueueEdit({ kind: 'add_event', name: draft.name.trim() });
            patch({ name: '' });
          }}
        >
          <Plus size={12} /> Add
        </button>
      </div>
      <div className="bgs-symbols-list">
        {filteredEvts.map(ev => (
          <div key={ev.index} className="bgs-symbol-row">
            <span className="bgs-symbol-idx">#{ev.index}</span>
            <input
              style={{ flex: 1 }}
              aria-label={`Event ${ev.index} name`}
              value={draft.renames[draftKey(ev)] ?? ev.name}
              onChange={e => rename(r => ({ ...r, [draftKey(ev)]: e.target.value }))}
              onBlur={e => {
                const val = e.target.value.trim();
                if (val && val !== ev.name) onQueueEdit({ kind: 'rename_event', index: ev.index, name: val });
                rename(r => dropDraft(r, draftKey(ev)));
              }}
            />
            <span className="bgs-pill">flags {ev.flags}</span>
            <button
              className="sidebar-action-btn"
              disabled={disabled}
              title="Delete event and renumber higher IDs"
              aria-label={`Delete event ${ev.index}`}
              onClick={() => onQueueEdit({ kind: 'remove_event', index: ev.index })}
            >
              <Trash2 size={12} />
            </button>
          </div>
        ))}
      </div>
    </section>
  );
}

export default function BgsSymbolBrowser({ model, onQueueEdit, disabled }: BgsSymbolBrowserProps) {
  const variables = useSymbolDraft();
  const events = useSymbolDraft();
  const [newVarType, setNewVarType] = useState(4);

  if (!model) {
    return (
      <div className="nif-view-empty">
        Open a Havok behavior `.hkx` file in the Behavior Graph tab to inspect and edit its Variables and Events.
      </div>
    );
  }

  return (
    <div className="bgs-symbols-grid">
      <VariablesPane model={model} onQueueEdit={onQueueEdit} disabled={disabled} {...variables}
                     type={newVarType} onType={setNewVarType} />
      <EventsPane model={model} onQueueEdit={onQueueEdit} disabled={disabled} {...events} />
    </div>
  );
}
