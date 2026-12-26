import { useMemo, type RefObject } from 'react';
import { BGS_EDGE_COLOR, type BgsGraphLayout, type BgsLayoutNode } from './bgsGraphLayout';
import type { useBgsViewport } from './useBgsViewport';

export interface BgsConnectDrag {
  from: number | null;
  start: (nodeIdx: number) => void;
  drop: (nodeIdx: number) => void;
  end: () => void;
}

interface Props {
  layout: BgsGraphLayout;
  canvasRef: RefObject<HTMLDivElement | null>;
  view: Omit<ReturnType<typeof useBgsViewport>, 'canvasRef'>;
  activeNodeIndex: number | null;
  matchedSet: Set<number>;
  drag: BgsConnectDrag;
  onSelect: (nodeIdx: number) => void;
}

function Node({ node, selected, matched, drag, onSelect }: {
  node: BgsLayoutNode; selected: boolean; matched: boolean; drag: BgsConnectDrag; onSelect: (nodeIdx: number) => void;
}) {
  return (
    <div
      className={`bgs-node family-${node.family} ${selected ? 'selected' : ''} ${matched ? 'matched' : ''} ${node.hasError ? 'error' : ''}`}
      style={{ left: node.x, top: node.y, width: node.width, height: node.height }}
      onClick={e => {
        e.stopPropagation();
        onSelect(node.index);
      }}
      onMouseUp={e => {
        if (drag.from !== null) {
          e.stopPropagation();
          drag.drop(node.index);
        }
      }}
    >
      <span className="bgs-port in" title="Drop connection here" />
      <div className="bgs-node-title" title={node.name}>{node.name}</div>
      <div className="bgs-node-sub" title={node.subtitle}>{node.subtitle}</div>
      <span
        className="bgs-port out"
        title="Drag to another node to connect"
        onMouseDown={e => {
          e.stopPropagation();
          drag.start(node.index);
        }}
      />
    </div>
  );
}

function Edges({ layout, visibleNodeSet, activeNodeIndex }: {
  layout: BgsGraphLayout; visibleNodeSet: Set<number>; activeNodeIndex: number | null;
}) {
  const visibleEdges = useMemo(
    () => layout.edges.filter(e => visibleNodeSet.has(e.from) || visibleNodeSet.has(e.to)), [layout, visibleNodeSet]);
  return (
    <svg className="bgs-edges-svg" width={layout.width} height={layout.height}>
      {visibleEdges.map(e => {
        const a = layout.nodeByIndex.get(e.from);
        const b = layout.nodeByIndex.get(e.to);
        if (!a || !b) return null;
        const x1 = a.x + a.width;
        const y1 = a.y + a.height / 2;
        const x2 = b.x;
        const y2 = b.y + b.height / 2;
        const dx = Math.max(32, Math.abs(x2 - x1) * 0.45);
        const d = `M ${x1} ${y1} C ${x1 + dx} ${y1}, ${x2 - dx} ${y2}, ${x2} ${y2}`;
        const active = activeNodeIndex === e.from || activeNodeIndex === e.to;
        return (
          <path
            key={e.id}
            d={d}
            fill="none"
            stroke={BGS_EDGE_COLOR[e.family]}
            strokeWidth={active ? 2.4 : 1.4}
            strokeOpacity={active ? 0.95 : 0.55}
          />
        );
      })}
    </svg>
  );
}

export function BgsGraphCanvas({ layout, canvasRef, view, activeNodeIndex, matchedSet, drag, onSelect }: Props) {
  const { pan, zoom, panning, viewportSize } = view;
  const viewportBounds = useMemo(() => {
    const margin = 260;
    return {
      minX: (-pan.x - margin) / zoom,
      maxX: (-pan.x + viewportSize.width + margin) / zoom,
      minY: (-pan.y - margin) / zoom,
      maxY: (-pan.y + viewportSize.height + margin) / zoom,
    };
  }, [pan.x, pan.y, zoom, viewportSize.width, viewportSize.height]);

  const visibleNodes = useMemo(
    () => layout.nodes.filter(
      n =>
        n.x + n.width >= viewportBounds.minX &&
        n.x <= viewportBounds.maxX &&
        n.y + n.height >= viewportBounds.minY &&
        n.y <= viewportBounds.maxY,
    ),
    [layout, viewportBounds],
  );

  const visibleNodeSet = useMemo(() => new Set(visibleNodes.map(n => n.index)), [visibleNodes]);

  return (
    <div
      ref={canvasRef}
      className={`bgs-canvas-wrap ${panning ? 'panning' : ''}`}
      onMouseDown={view.startPan}
      onMouseMove={view.movePan}
      onMouseUp={drag.end}
      onMouseLeave={drag.end}
      onWheel={view.wheel}
    >
      <div
        className="bgs-canvas-stage"
        style={{
          width: layout.width,
          height: layout.height,
          transform: `translate(${pan.x}px, ${pan.y}px) scale(${zoom})`,
        }}
      >
        <Edges layout={layout} visibleNodeSet={visibleNodeSet} activeNodeIndex={activeNodeIndex} />

        {visibleNodes.map(node => (
          <Node key={node.index} node={node} selected={activeNodeIndex === node.index} matched={matchedSet.has(node.index)}
                drag={drag} onSelect={onSelect} />
        ))}
      </div>
      <div className="bgs-legend">
        <span><i className="bgs-dot" style={{ background: BGS_EDGE_COLOR.stateMachine }} />State Machine</span>
        <span><i className="bgs-dot" style={{ background: BGS_EDGE_COLOR.blender }} />Blender</span>
        <span><i className="bgs-dot" style={{ background: BGS_EDGE_COLOR.clip }} />Clip</span>
        <span><i className="bgs-dot" style={{ background: BGS_EDGE_COLOR.modifier }} />Modifier</span>
        <span><i className="bgs-dot" style={{ background: BGS_EDGE_COLOR.selector }} />Selector</span>
      </div>
    </div>
  );
}
