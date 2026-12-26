import { useEffect, useReducer, useRef, type RefObject } from 'react';
import { emptyDocument, type BpDocument } from '../../../Blueprint/graphModel';
import { graphReducer, initialState, type GraphAction } from '../../../Blueprint/graphReducer';
import type { Positions } from './useBehaviorSession';

type Loadable = { doc: BpDocument } | null;

export function useStateCanvas(path: string, blueprint: Loadable, positionsRef: RefObject<Positions>) {
  const [graph, dispatch] = useReducer(graphReducer, undefined, () => initialState({ ...emptyDocument('behavior'), id: 'behavior-empty' }));
  const selectedRef = useRef<string[]>([]);

  useEffect(() => {
    positionsRef.current = Object.fromEntries(graph.doc.nodes.map(n => [n.id, { x: n.x, y: n.y }]));
  }, [graph.doc, positionsRef]);

  useEffect(() => {
    selectedRef.current = graph.selection.nodes;
  }, [graph.selection]);

  useEffect(() => {
    if (!blueprint) return;
    dispatch({
      type: 'LOAD',
      doc: { ...blueprint.doc, nodes: blueprint.doc.nodes.map(n => ({ ...n, ...(positionsRef.current[n.id] ?? {}) })) },
    });
    const still = selectedRef.current.filter(id => blueprint.doc.nodes.some(n => n.id === id));
    if (still.length > 0) dispatch({ type: 'SELECT', ids: still });
  }, [blueprint, positionsRef]);

  useEffect(() => {
    positionsRef.current = {};
    selectedRef.current = [];
  }, [path, positionsRef]);

  return { graph, dispatch };
}

export function useGeneratorCanvas(path: string, blueprint: Loadable) {
  const [generators, dispatch] = useReducer(graphReducer, undefined, () => initialState({ ...emptyDocument('behavior'), id: 'generators-empty' }));
  const positionsRef = useRef<{ id: string; at: Positions }>({ id: '', at: {} });
  const selectedRef = useRef<string[]>([]);

  useEffect(() => {
    positionsRef.current = { id: generators.doc.id, at: Object.fromEntries(generators.doc.nodes.map(n => [n.id, { x: n.x, y: n.y }])) };
  }, [generators.doc]);

  useEffect(() => {
    selectedRef.current = generators.selection.nodes;
  }, [generators.selection]);

  useEffect(() => {
    if (!blueprint) return;
    const keep = positionsRef.current.id === blueprint.doc.id ? positionsRef.current.at : {};
    dispatch({
      type: 'LOAD',
      doc: { ...blueprint.doc, nodes: blueprint.doc.nodes.map(n => ({ ...n, ...(keep[n.id] ?? {}) })) },
    });
    const still = selectedRef.current.filter(id => blueprint.doc.nodes.some(n => n.id === id));
    if (still.length > 0) dispatch({ type: 'SELECT', ids: still });
  }, [blueprint]);

  useEffect(() => {
    positionsRef.current = { id: '', at: {} };
    selectedRef.current = [];
  }, [path]);

  const intercept = (action: GraphAction) => {
    switch (action.type) {
      case 'SELECT': case 'SELECT_NONE': case 'MOVE_NODES': case 'SET_POSITIONS':
        dispatch(action);
        return;
      default:
    }
  };

  return { generators, intercept };
}
