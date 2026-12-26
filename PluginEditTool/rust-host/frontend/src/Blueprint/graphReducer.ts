import type { BpDocument, BpNode, BpNodeDef, BpPinKind, BpWire } from './graphModel';
import { newId } from './graphModel';

export interface BpSelection {
  nodes: string[];
  wires: string[];
}

export interface GraphState {
  doc: BpDocument;
  selection: BpSelection;
  past: BpDocument[];
  future: BpDocument[];
}

export type GraphAction =
  | { type: 'LOAD'; doc: BpDocument }
  | { type: 'SET_HEADER'; header: Partial<BpDocument['header']> }
  | { type: 'SET_VARIABLES'; variables: BpDocument['variables'] }
  | { type: 'ADD_NODE'; node: BpNode; wire?: Omit<BpWire, 'id'>; wireKind?: BpPinKind }
  | { type: 'MOVE_NODES'; ids: string[]; dx: number; dy: number }
  | { type: 'SET_POSITIONS'; positions: Record<string, { x: number; y: number }> }
  | { type: 'SET_PIN_VALUE'; nodeId: string; pinId: string; valueType: string; value: string }
  | { type: 'SET_CONFIG'; nodeId: string; key: string; value: string }
  | { type: 'ADD_WIRE'; wire: Omit<BpWire, 'id'>; defs: Record<string, BpNodeDef> }
  | { type: 'DELETE_SELECTION' }
  | { type: 'PASTE'; nodes: BpNode[]; wires: BpWire[]; dx: number; dy: number }
  | { type: 'SELECT'; ids: string[]; wires?: string[]; additive?: boolean }
  | { type: 'SELECT_NONE' }
  | { type: 'UNDO' }
  | { type: 'REDO' };

const HISTORY_LIMIT = 100;

export const initialState = (doc: BpDocument): GraphState => ({
  doc,
  selection: { nodes: [], wires: [] },
  past: [],
  future: [],
});

const pushHistory = (state: GraphState, doc: BpDocument): GraphState => ({
  ...state,
  doc,
  past: [...state.past, state.doc].slice(-HISTORY_LIMIT),
  future: [],
});

type ActionOf<T extends GraphAction['type']> = Extract<GraphAction, { type: T }>;

const editNode = (state: GraphState, nodeId: string, edit: (node: BpNode) => BpNode): GraphState =>
  pushHistory(state, {
    ...state.doc,
    nodes: state.doc.nodes.map((n) => (n.id === nodeId ? edit(n) : n)),
  });

const withoutConflicts = (
  wires: BpWire[], wire: Omit<BpWire, 'id'>, fromKind?: BpPinKind, toKind?: BpPinKind,
) => wires.filter((w) => {
  if (toKind === 'data' && w.to.node === wire.to.node && w.to.pin === wire.to.pin) return false;
  if (fromKind === 'exec' && w.from.node === wire.from.node && w.from.pin === wire.from.pin) return false;
  return true;
});

function addNode(state: GraphState, { node, wire, wireKind }: ActionOf<'ADD_NODE'>): GraphState {
  const wires = wire
    ? [...withoutConflicts(state.doc.wires, wire, wireKind, wireKind), { id: newId('w'), ...wire }]
    : state.doc.wires;
  return {
    ...pushHistory(state, { ...state.doc, nodes: [...state.doc.nodes, node], wires }),
    selection: { nodes: [node.id], wires: [] },
  };
}

function moveNodes(state: GraphState, { ids, dx, dy }: ActionOf<'MOVE_NODES'>): GraphState {
  const moving = new Set(ids);
  return pushHistory(state, {
    ...state.doc,
    nodes: state.doc.nodes.map((n) => (moving.has(n.id) ? { ...n, x: n.x + dx, y: n.y + dy } : n)),
  });
}

function addWire(state: GraphState, { wire, defs }: ActionOf<'ADD_WIRE'>): GraphState {
  const fromPin = defs[wire.from.node]?.pins.find((p) => p.id === wire.from.pin);
  const toPin = defs[wire.to.node]?.pins.find((p) => p.id === wire.to.pin);
  if (!fromPin || !toPin) return state;

  return pushHistory(state, {
    ...state.doc,
    wires: [...withoutConflicts(state.doc.wires, wire, fromPin.kind, toPin.kind), { id: newId('w'), ...wire }],
  });
}

function deleteSelection(state: GraphState): GraphState {
  const nodes = new Set(state.selection.nodes);
  const wires = new Set(state.selection.wires);
  if (nodes.size === 0 && wires.size === 0) return state;

  return {
    ...pushHistory(state, {
      ...state.doc,
      nodes: state.doc.nodes.filter((n) => !nodes.has(n.id)),
      wires: state.doc.wires.filter(
        (w) => !wires.has(w.id) && !nodes.has(w.from.node) && !nodes.has(w.to.node),
      ),
    }),
    selection: { nodes: [], wires: [] },
  };
}

function setPositions(state: GraphState, { positions }: ActionOf<'SET_POSITIONS'>): GraphState {
  return pushHistory(state, {
    ...state.doc,
    nodes: state.doc.nodes.map((n) => (positions[n.id] ? { ...n, ...positions[n.id] } : n)),
  });
}

function paste(state: GraphState, action: ActionOf<'PASTE'>): GraphState {
  const remap = new Map(action.nodes.map((n) => [n.id, newId('n')]));
  const nodes = action.nodes.map((n) => ({
    ...n,
    id: remap.get(n.id)!,
    x: n.x + action.dx,
    y: n.y + action.dy,
  }));
  const wires = action.wires
    .filter((w) => remap.has(w.from.node) && remap.has(w.to.node))
    .map((w) => ({
      id: newId('w'),
      from: { node: remap.get(w.from.node)!, pin: w.from.pin },
      to: { node: remap.get(w.to.node)!, pin: w.to.pin },
    }));

  return {
    ...pushHistory(state, {
      ...state.doc,
      nodes: [...state.doc.nodes, ...nodes],
      wires: [...state.doc.wires, ...wires],
    }),
    selection: { nodes: nodes.map((n) => n.id), wires: [] },
  };
}

function select(state: GraphState, { ids, wires, additive }: ActionOf<'SELECT'>): GraphState {
  return {
    ...state,
    selection: additive
      ? {
          nodes: Array.from(new Set([...state.selection.nodes, ...ids])),
          wires: Array.from(new Set([...state.selection.wires, ...(wires ?? [])])),
        }
      : { nodes: ids, wires: wires ?? [] },
  };
}

function undo(state: GraphState): GraphState {
  if (state.past.length === 0) return state;
  const doc = state.past[state.past.length - 1];
  return {
    doc,
    selection: { nodes: [], wires: [] },
    past: state.past.slice(0, -1),
    future: [state.doc, ...state.future].slice(0, HISTORY_LIMIT),
  };
}

function redo(state: GraphState): GraphState {
  if (state.future.length === 0) return state;
  const [doc, ...rest] = state.future;
  return {
    doc,
    selection: { nodes: [], wires: [] },
    past: [...state.past, state.doc].slice(-HISTORY_LIMIT),
    future: rest,
  };
}

export function graphReducer(state: GraphState, action: GraphAction): GraphState {
  switch (action.type) {
    case 'LOAD':
      return initialState(action.doc);
    case 'SET_HEADER':
      return pushHistory(state, { ...state.doc, header: { ...state.doc.header, ...action.header } });
    case 'SET_VARIABLES':
      return pushHistory(state, { ...state.doc, variables: action.variables });
    case 'ADD_NODE':
      return addNode(state, action);
    case 'MOVE_NODES':
      return moveNodes(state, action);
    case 'SET_PIN_VALUE':
      return editNode(state, action.nodeId, (n) => ({
        ...n,
        pinValues: { ...(n.pinValues ?? {}), [action.pinId]: { type: action.valueType, value: action.value } },
      }));
    case 'SET_CONFIG':
      return editNode(state, action.nodeId, (n) => ({
        ...n,
        config: { ...(n.config ?? {}), [action.key]: action.value },
      }));
    case 'ADD_WIRE':
      return addWire(state, action);
    case 'DELETE_SELECTION':
      return deleteSelection(state);
    case 'SET_POSITIONS':
      return setPositions(state, action);
    case 'PASTE':
      return paste(state, action);
    case 'SELECT':
      return select(state, action);
    case 'SELECT_NONE':
      return { ...state, selection: { nodes: [], wires: [] } };
    case 'UNDO':
      return undo(state);
    case 'REDO':
      return redo(state);
    default:
      return state;
  }
}
