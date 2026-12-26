import { useCallback, useState } from 'react';
import type { BpDocument, BpNodeDef } from './graphModel';
import { canConnect, newId } from './graphModel';
import type { GraphAction } from './graphReducer';
import { autoLayout } from './layout';
import type { GraphHost, NodeRequest } from './panelHooks';

export function useNodeDefs(graph: GraphHost) {
  const [defs, setDefs] = useState<Record<string, BpNodeDef>>({});

  const signature = useCallback(async (type: string): Promise<BpNodeDef | null> => {
    if (defs[type]) return defs[type];
    if (!graph) return null;
    const raw = await graph.GetNodeSignature(type);
    if (raw.startsWith('Error:')) return null;
    const parsed = JSON.parse(raw) as BpNodeDef;
    setDefs((current) => ({ ...current, [parsed.type]: parsed }));
    return parsed;
  }, [defs, graph]);

  return { defs, signature };
}

function linkFrom(
  doc: BpDocument,
  defs: Record<string, BpNodeDef>,
  from: { node: string; pin: string },
  nodeId: string,
  def: BpNodeDef,
) {
  const sourceNode = doc.nodes.find((n) => n.id === from.node);
  const source = sourceNode && defs[sourceNode.def]?.pins.find((p) => p.id === from.pin);
  if (!source) return undefined;
  const target = def.pins.find((p) => canConnect(source, p));
  if (!target) return undefined;
  const end = { node: nodeId, pin: target.id };
  return {
    wire: source.dir === 'out' ? { from, to: end } : { from: end, to: from },
    wireKind: source.kind,
  };
}

export function useGraphEdits({ doc, nodes: { defs, signature }, dispatch, setStatus, setPicker }: {
  doc: BpDocument;
  nodes: ReturnType<typeof useNodeDefs>;
  dispatch: (action: GraphAction) => void;
  setStatus: (status: string) => void;
  setPicker: (picker: NodeRequest | null) => void;
}) {
  const createNode = useCallback(async (
    type: string, x: number, y: number, from?: { node: string; pin: string },
  ) => {
    const def = await signature(type);
    if (!def) { setStatus(`No node type '${type}'.`); return; }

    const node = { id: newId('n'), def: type, kind: def.kind, x, y };
    const link = from && linkFrom(doc, defs, from, node.id, def);
    dispatch({ type: 'ADD_NODE', node, ...link });
    setPicker(null);
  }, [signature, doc, defs, dispatch, setStatus, setPicker]);

  const tidy = useCallback(() => {
    const positions = autoLayout(doc, defs);
    if (Object.keys(positions).length > 0) dispatch({ type: 'SET_POSITIONS', positions });
  }, [doc, defs, dispatch]);

  return { createNode, tidy };
}
