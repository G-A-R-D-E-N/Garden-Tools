import { useCallback, useMemo, useRef, useState } from 'react';
import type { BpDiagnostic, BpDocument, BpNode, BpNodeDef, BpPinDef } from './graphModel';
import { pinAnchor, wirePath } from './graphModel';
import Minimap from './Minimap';
import type { GraphAction, BpSelection } from './graphReducer';
import BlueprintNode from './BlueprintNode';
import CanvasWires from './CanvasWires';
import { useCanvasApi, useCanvasViewport, type CanvasApi } from './canvasViewport';
import { startCanvasDrag, startNodeDrag, startWireDrag, type ConnectState, type DragOffsets } from './canvasGestures';

export type { CanvasApi };

interface Props {
  doc: BpDocument;
  defs: Record<string, BpNodeDef>;
  selection: BpSelection;
  diagByNode: Map<string, BpDiagnostic[]>;
  diagByPin: Map<string, BpDiagnostic[]>;
  dispatch: (action: GraphAction) => void;
  onRequestNode: (worldX: number, worldY: number, from?: { node: string; pin: string }) => void;
  apiRef?: React.MutableRefObject<CanvasApi | null>;


  onContextMenu?: (event: React.MouseEvent) => void;
}

export default function BlueprintCanvas({
  doc, defs, selection, diagByNode, diagByPin, dispatch, onRequestNode, apiRef, onContextMenu,
}: Props) {
  const marqueeRef = useRef<HTMLDivElement | null>(null);
  const previewRef = useRef<SVGPathElement | null>(null);

  const nodeElements = useRef(new Map<string, HTMLDivElement>());
  const wireElements = useRef(new Map<string, SVGPathElement>());
  const draggedOffsets = useRef<DragOffsets | null>(null);

  const [connect, setConnect] = useState<ConnectState | null>(null);

  const nodeById = useMemo(
    () => new Map(doc.nodes.map((n) => [n.id, n])), [doc.nodes],
  );

  const viewport = useCanvasViewport();
  const { canvasRef, nodeLayerRef, wireGroupRef, view, toWorld, stage, centreOn } = viewport;

  const redrawWires = useCallback((movedIds?: Set<string>) => {
    for (const wire of doc.wires) {
      if (movedIds && !movedIds.has(wire.from.node) && !movedIds.has(wire.to.node)) continue;
      const path = wireElements.current.get(wire.id);
      const fromNode = nodeById.get(wire.from.node);
      const toNode = nodeById.get(wire.to.node);
      if (!path || !fromNode || !toNode) continue;

      const offsets = draggedOffsets.current;
      const a = pinAnchor(shift(fromNode, offsets), defs[fromNode.def], wire.from.pin, 'out');
      const b = pinAnchor(shift(toNode, offsets), defs[toNode.def], wire.to.pin, 'in');
      path.setAttribute('d', wirePath(a.x, a.y, b.x, b.y));
    }
  }, [doc.wires, nodeById, defs]);

  const onCanvasPointerDown = (event: React.PointerEvent) =>
    startCanvasDrag(event, { viewport, marqueeRef, doc, defs, dispatch });

  const onNodePointerDown = (event: React.PointerEvent, nodeId: string) =>
    startNodeDrag(event, nodeId, {
      selection, nodeById, viewport, nodeElements, draggedOffsets, redrawWires, dispatch,
    });

  const onPinPointerDown = (event: React.PointerEvent, nodeId: string, pin: BpPinDef) =>
    startWireDrag(event, nodeId, pin, {
      doc, defs, nodeById, toWorld, previewRef, setConnect, onRequestNode, dispatch,
    });

  useCanvasApi(apiRef, viewport, nodeById, dispatch);

  const selectedNodes = useMemo(() => new Set(selection.nodes), [selection.nodes]);

  return (
    <div
      className="bp-canvas"
      ref={canvasRef}
      onPointerDown={onCanvasPointerDown}
      onDoubleClick={(e) => {
        const world = toWorld(e.clientX, e.clientY);
        onRequestNode(world.x, world.y);
      }}
      onContextMenu={(e) => {
        if (!onContextMenu) return;
        e.preventDefault();
        onContextMenu(e);
      }}
    >
      <CanvasWires
        doc={doc}
        defs={defs}
        nodeById={nodeById}
        selected={selection.wires}
        groupRef={wireGroupRef}
        previewRef={previewRef}
        wireElements={wireElements}
      />

      <div className="bp-nodes" ref={nodeLayerRef}>
        {doc.nodes.map((node) => (
          <BlueprintNode
            key={node.id}
            node={node}
            def={defs[node.def]}
            selected={selectedNodes.has(node.id)}
            diagnostics={diagByNode.get(node.id)}
            diagByPin={diagByPin}
            connect={connect}
            registerElement={(el) => {
              if (el) nodeElements.current.set(node.id, el);
              else nodeElements.current.delete(node.id);
            }}
            onPointerDown={onNodePointerDown}
            onPinPointerDown={onPinPointerDown}
            dispatch={dispatch}
          />
        ))}
      </div>

      <div className="bp-marquee" ref={marqueeRef} />
      <div className="bp-zoom">{Math.round(view.k * 100)}%</div>

      <Minimap
        doc={doc}
        defs={defs}
        selection={selection.nodes}
        view={view}
        stage={stage}
        onGoTo={(x, y) => centreOn(x, y)}
      />
    </div>
  );
}

const shift = (
  node: BpNode,
  offsets: Map<string, { dx: number; dy: number }> | null,
): BpNode => {
  const offset = offsets?.get(node.id);
  return offset ? { ...node, x: node.x + offset.dx, y: node.y + offset.dy } : node;
};
