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

export default function BgsSymbolBrowser({ model, onQueueEdit, disabled }: BgsSymbolBrowserProps) {
  const [varQuery, setVarQuery] = useState('');
  const [evtQuery, setEvtQuery] = useState('');
  const [newVarName, setNewVarName] = useState('');
  const [newVarType, setNewVarType] = useState(4);
  const [newEvtName, setNewEvtName] = useState('');
  const [varRenames, setVarRenames] = useState<Record<string, string>>({});
  const [evtRenames, setEvtRenames] = useState<Record<string, string>>({});

  const filteredVars = useMemo(() => {
    if (!model) return [];
    const q = varQuery.trim().toLowerCase();
    return model.variables
      .map((v, index) => ({ ...v, index }))
      .filter(v => !q || v.name.toLowerCase().includes(q) || String(v.index) === q);
  }, [model, varQuery]);

  const filteredEvts = useMemo(() => {
    if (!model) return [];
    const q = evtQuery.trim().toLowerCase();
    return model.events
      .map((e, index) => ({ ...e, index }))
      .filter(e => !q || e.name.toLowerCase().includes(q) || String(e.index) === q);
  }, [model, evtQuery]);

  if (!model) {
    return (
      <div className="nif-view-empty">
        Open a Havok behavior `.hkx` file in the Behavior Graph tab to inspect and edit its Variables and Events.
      </div>
    );
  }

  return (
    <div className="bgs-symbols-grid">
      <section className="bgs-symbols-pane" aria-label="Graph variables">
        <div className="bgs-section-title">Variables ({model.variables.length})</div>
        <input
          className="bgs-filter-input"
          aria-label="Filter graph variables"
          value={varQuery}
          onChange={e => setVarQuery(e.target.value)}
          placeholder="Search variables by name or index…"
        />
        <div className="bgs-topbar" style={{ padding: 6 }}>
          <input
            className="bgs-filter-input"
            aria-label="Add variable name"
            value={newVarName}
            onChange={e => setNewVarName(e.target.value)}
            placeholder="New variable name"
          />
          <select
            aria-label="Add variable type"
            value={newVarType}
            onChange={e => setNewVarType(Number(e.target.value))}
          >
            {VARIABLE_TYPES.map((t, i) => <option key={t} value={i}>{t}</option>)}
          </select>
          <button
            className="sidebar-action-btn"
            disabled={disabled || !newVarName.trim()}
            onClick={() => {
              onQueueEdit({ kind: 'add_variable', name: newVarName.trim(), flags: newVarType });
              setNewVarName('');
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
                value={varRenames[draftKey(v)] ?? v.name}
                onChange={e => setVarRenames(r => ({ ...r, [draftKey(v)]: e.target.value }))}
                onBlur={e => {
                  const val = e.target.value.trim();
                  if (val && val !== v.name) onQueueEdit({ kind: 'rename_variable', index: v.index, name: val });
                  setVarRenames(r => dropDraft(r, draftKey(v)));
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

      <section className="bgs-symbols-pane" aria-label="Graph events">
        <div className="bgs-section-title">Events ({model.events.length})</div>
        <input
          className="bgs-filter-input"
          aria-label="Filter graph events"
          value={evtQuery}
          onChange={e => setEvtQuery(e.target.value)}
          placeholder="Search events by name or index…"
        />
        <div className="bgs-topbar" style={{ padding: 6 }}>
          <input
            className="bgs-filter-input"
            aria-label="Add event name"
            value={newEvtName}
            onChange={e => setNewEvtName(e.target.value)}
            placeholder="New event name"
          />
          <button
            className="sidebar-action-btn"
            disabled={disabled || !newEvtName.trim()}
            onClick={() => {
              onQueueEdit({ kind: 'add_event', name: newEvtName.trim() });
              setNewEvtName('');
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
                value={evtRenames[draftKey(ev)] ?? ev.name}
                onChange={e => setEvtRenames(r => ({ ...r, [draftKey(ev)]: e.target.value }))}
                onBlur={e => {
                  const val = e.target.value.trim();
                  if (val && val !== ev.name) onQueueEdit({ kind: 'rename_event', index: ev.index, name: val });
                  setEvtRenames(r => dropDraft(r, draftKey(ev)));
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
    </div>
  );
}
