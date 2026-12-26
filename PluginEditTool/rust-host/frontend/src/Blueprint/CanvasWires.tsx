import type { MutableRefObject, Ref } from 'react';
import type { BpDocument, BpNode, BpNodeDef } from './graphModel';
import { pinAnchor, wirePath } from './graphModel';

export default function CanvasWires({ doc, defs, nodeById, selected, groupRef, previewRef, wireElements }: {
  doc: BpDocument;
  defs: Record<string, BpNodeDef>;
  nodeById: Map<string, BpNode>;
  selected: string[];
  groupRef: Ref<SVGGElement>;
  previewRef: Ref<SVGPathElement>;
  wireElements: MutableRefObject<Map<string, SVGPathElement>>;
}) {
  return (
    <svg className="bp-wires">
      <g ref={groupRef}>
        {doc.wires.map((wire) => {
          const fromNode = nodeById.get(wire.from.node);
          const toNode = nodeById.get(wire.to.node);
          if (!fromNode || !toNode) return null;

          const a = pinAnchor(fromNode, defs[fromNode.def], wire.from.pin, 'out');
          const b = pinAnchor(toNode, defs[toNode.def], wire.to.pin, 'in');
          const isExec = defs[fromNode.def]?.pins
            .find((p) => p.id === wire.from.pin)?.kind === 'exec';

          return (
            <path
              key={wire.id}
              ref={(el) => {
                if (el) wireElements.current.set(wire.id, el);
                else wireElements.current.delete(wire.id);
              }}
              className={`bp-wire ${isExec ? 'bp-wire-exec' : ''} ${
                selected.includes(wire.id) ? 'bp-wire-selected' : ''}`}
              d={wirePath(a.x, a.y, b.x, b.y)}
            />
          );
        })}
        <path ref={previewRef} className="bp-wire bp-wire-preview" d="" />
      </g>
    </svg>
  );
}
