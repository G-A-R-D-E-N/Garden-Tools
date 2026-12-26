import { useMemo } from 'react';
import BlueprintCanvas from '../../../Blueprint/BlueprintCanvas';
import type { BpDiagnostic } from '../../../Blueprint/graphModel';
import type { GraphAction } from '../../../Blueprint/graphReducer';
import type { BehaviorBlueprint, HkxAuthoringModel, HkxAuthoringTransition } from './behaviorAuthoringClient';
import { connection, ownerOf, removalEdits, stateIdOf, type BehaviorDrafts, type PatchDrafts, type Pending, type QueueEdit } from './behaviorEditorModel';
import type { useStateCanvas } from './useBehaviorCanvases';
import type { useBehaviorSession } from './useBehaviorSession';

const NO_PINS = new Map<string, BpDiagnostic[]>();

function PendingTransition({ model, pending, event, patch, queue, onDone }: {
  model: HkxAuthoringModel; pending: Pending; event: number; patch: PatchDrafts; queue: QueueEdit; onDone: () => void;
}) {
  const confirm = () => {
    queue({ kind: 'add_transition', state_machine: pending.state_machine, state: pending.state,
            index: model.transitions.filter(t => t.state_machine === pending.state_machine && t.state === pending.state).length,
            transition: { event_id: event, to_state_id: stateIdOf(model, pending.toState) } });
    onDone();
  };
  return (
    <form className="hkx-tool-body" aria-label="New transition" onSubmit={e => { e.preventDefault(); confirm(); }}>
      <span className="hkx-status">New transition to {model.states[pending.toState]?.name || `state ${pending.toState}`}:</span>
      <div className="hkx-field">
        <select aria-label="Transition event" value={event} onChange={e => patch({ pendingEvent: Number(e.target.value) })}>
          {model.events.map((ev, at) => <option key={at} value={at}>{at}: {ev.name}</option>)}
        </select>
      </div>
      <div className="hkx-action-row">
        <button type="submit" className="sidebar-action-btn">Queue transition</button>
        <button type="button" className="sidebar-action-btn" onClick={onDone}>Cancel</button>
      </div>
    </form>
  );
}

function TransitionList({ model, run, machine, queue }: {
  model: HkxAuthoringModel; run: HkxAuthoringTransition[]; machine: number; queue: QueueEdit;
}) {
  return (
    <ul className="hkx-list" role="list" aria-label="Transitions of the selected state">
      {run.map((t, at) => (
        <li key={t.index}>
          <select aria-label={`Event of transition ${at}`} value={t.event_id}
                  onChange={e => queue({ kind: 'set_transition', state_machine: machine, state: t.state, index: at,
                                         transition: { ...t, event_id: Number(e.target.value) } })}>
            {model.events.map((ev, i) => <option key={i} value={i}>{i}: {ev.name}</option>)}
          </select>
          {' '}to state id {t.to_state_id}, priority {t.priority}
          <button className="sidebar-action-btn" onClick={() => queue({ kind: 'remove_transition', state_machine: machine, state: t.state, index: at })}>
            Remove transition {at}
          </button>
        </li>
      ))}
    </ul>
  );
}

function StateActions({ model, owner, machine, queue }: {
  model: HkxAuthoringModel; owner: number; machine: number; queue: QueueEdit;
}) {
  return (
    <div className="hkx-action-row">
      <button className="sidebar-action-btn"
              onClick={() => queue({ kind: 'set_start_state', state_machine: machine, value: model.states[owner].state_id })}>
        Make state {model.states[owner].state_id} the start state
      </button>
      <button className="sidebar-action-btn"
              onClick={() => queue({ kind: 'remove_state', state_machine: machine, state: owner })}>
        Remove state {model.states[owner].state_id}
      </button>
    </div>
  );
}

function NewStateForm({ model, machine, newState, patch, queue, onError }: {
  model: HkxAuthoringModel; machine: number; newState: BehaviorDrafts['newState']; patch: PatchDrafts; queue: QueueEdit;
  onError: (text: string) => void;
}) {
  const queueState = () => {
    const run = model.states.filter(s => s.state_machine === machine);
    const id = newState.id.trim() === '' ? Math.max(-1, ...run.map(s => s.state_id)) + 1 : Number(newState.id);
    const node = Number(newState.node);
    if (!newState.name.trim() || !Number.isInteger(id) || newState.node.trim() === '' || !Number.isInteger(node) || node < 0) {
      onError('a new state needs a name, a whole state id and a generator node index');
      return;
    }
    onError('');
    queue({ kind: 'add_state', state_machine: machine, name: newState.name.trim(), value: id, node });
    patch({ newState: { name: '', id: '', node: '' } });
  };
  return (
    <div className="hkx-tool-body">
      <div className="hkx-field">
        <span className="hkx-field-label">New state name</span>
        <input aria-label="New state name" value={newState.name} onChange={e => patch({ newState: { ...newState, name: e.target.value } })} />
      </div>
      <div className="hkx-field-row">
        <div className="hkx-field">
          <span className="hkx-field-label">State ID</span>
          <input aria-label="New state id" placeholder="next free" value={newState.id}
                 onChange={e => patch({ newState: { ...newState, id: e.target.value } })} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Generator node</span>
          <input aria-label="New state generator node" value={newState.node}
                 onChange={e => patch({ newState: { ...newState, node: e.target.value } })} />
        </div>
      </div>
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" onClick={queueState}>Add state</button>
      </div>
    </div>
  );
}

function stateIntercept(model: HkxAuthoringModel, { machine, queue, setPending }: ReturnType<typeof useBehaviorSession>,
                        { graph, dispatch }: ReturnType<typeof useStateCanvas>) {
  const connect = (from: { node: string; pin: string }, to: { node: string }) => {
    const made = connection(model, machine, from, to);
    if (!made) return;
    if ('pending' in made) setPending(made.pending);
    else queue(made.edit);
  };

  const removeSelected = () => {
    for (const edit of removalEdits(model, graph.selection.wires)) queue(edit);
  };

  return (action: GraphAction) => {
    switch (action.type) {
      case 'SELECT': case 'SELECT_NONE': case 'MOVE_NODES': case 'SET_POSITIONS':
        dispatch(action);
        return;
      case 'ADD_WIRE':
        connect(action.wire.from, action.wire.to);
        return;
      case 'DELETE_SELECTION':
        removeSelected();
        return;
      default:
    }
  };
}

export function StateMachineEditor({ model, blueprint, canvas, session, drafts, patch }: {
  model: HkxAuthoringModel; blueprint: BehaviorBlueprint; canvas: ReturnType<typeof useStateCanvas>;
  session: ReturnType<typeof useBehaviorSession>; drafts: BehaviorDrafts; patch: PatchDrafts;
}) {
  const { machine, pending, queue, setPending } = session;
  const { graph } = canvas;
  const diagByNode = useMemo(() => {
    const map = new Map<string, BpDiagnostic[]>();
    for (const d of blueprint.diagnostics) map.set(d.nodeId ?? '', [...(map.get(d.nodeId ?? '') ?? []), d]);
    return map;
  }, [blueprint]);

  const intercept = stateIntercept(model, session, canvas);

  const owner = graph.selection.nodes[0] ? ownerOf(graph.selection.nodes[0]) : null;
  const run = owner !== null ? model.transitions.filter(t => t.state_machine === machine && t.state === owner) : [];

  return (
    <>
      <label className="hkx-field">
        <span className="hkx-field-label">State machine</span>
        <select aria-label="State machine" value={machine} onChange={e => { session.setMachine(Number(e.target.value)); setPending(null); }}>
          {model.state_machines.map((_m, at) => <option key={at} value={at}>machine {at}</option>)}
        </select>
      </label>
      <div style={{ height: 360, position: 'relative' }}>
        <BlueprintCanvas doc={graph.doc} defs={blueprint.defs} selection={graph.selection} diagByNode={diagByNode}
                         diagByPin={NO_PINS} dispatch={intercept} onRequestNode={() => undefined} />
      </div>
      {pending ? (
        <PendingTransition model={model} pending={pending} event={drafts.pendingEvent} patch={patch} queue={queue}
                           onDone={() => setPending(null)} />
      ) : null}
      {run.length > 0 ? <TransitionList model={model} run={run} machine={machine} queue={queue} /> : null}
      {owner !== null && owner >= 0 && model.states[owner] ? (
        <StateActions model={model} owner={owner} machine={machine} queue={queue} />
      ) : null}
      <NewStateForm model={model} machine={machine} newState={drafts.newState} patch={patch} queue={queue} onError={session.setError} />
    </>
  );
}
