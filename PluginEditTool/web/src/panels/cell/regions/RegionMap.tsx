import { useRef, useState } from 'react';
import {
  CELL_SIZE, colorCss, emptyExtent, fitView, gridLines, growExtent, insertVertex, moveVertex, nearestEdge,
  nearestVertex, pointInPolygon, removeVertex, toScreen, toWorld, type Point,
} from './regionGeometry';
import type { Region, RegionArea } from './regionModel';

const WIDTH = 640;
const HEIGHT = 420;
const HIT_RADIUS = 9;

interface Drag {
  area: number;
  vertex: number;
  points: Point[];
  original: Point[];
}

export default function RegionMap({ regions, selectedKey, areas, onSelect, onPreview, onCommit }: {
  regions: Region[];
  selectedKey: string | null;
  areas: RegionArea[];
  onSelect: (key: string) => void;
  onPreview: (areaIndex: number, points: Point[]) => void;
  onCommit: (areaIndex: number, points: Point[]) => void;
}) {
  const svg = useRef<SVGSVGElement>(null);
  const [drag, setDrag] = useState<Drag | null>(null);

  const shown = regions.map(region => (region.formKey === selectedKey ? { ...region, areas } : region));
  let extent = emptyExtent();
  for (const region of shown) for (const area of region.areas) extent = growExtent(extent, area.points);
  const view = fitView(extent, WIDTH, HEIGHT);
  const grid = gridLines(view.extent);
  const path = (points: Point[]) => points.map(p => toScreen(view, ...p).join(',')).join(' ');

  const local = (e: { clientX: number; clientY: number }): Point => {
    const box = svg.current!.getBoundingClientRect();
    return [(e.clientX - box.left) * (WIDTH / box.width), (e.clientY - box.top) * (HEIGHT / box.height)];
  };

  const onPointerDown = (e: React.PointerEvent<SVGSVGElement>) => {
    if (e.button !== 0) return;
    const [px, py] = local(e);
    const selected = shown.find(region => region.formKey === selectedKey);
    if (selected) {
      for (let area = 0; area < selected.areas.length; area++) {
        const points = selected.areas[area].points;
        const vertex = nearestVertex(view, points, px, py, HIT_RADIUS);
        if (vertex !== null) {
          svg.current!.setPointerCapture(e.pointerId);
          setDrag({ area, vertex, points, original: points });
          return;
        }
        const edge = nearestEdge(view, points, px, py, HIT_RADIUS);
        if (edge) {
          const next = insertVertex(points, edge.after, edge.point);
          svg.current!.setPointerCapture(e.pointerId);
          setDrag({ area, vertex: edge.after + 1, points: next, original: points });
          onPreview(area, next);
          return;
        }
      }
    }
    const [wx, wy] = toWorld(view, px, py);
    const hit = [...shown].reverse().find(region => region.areas.some(area => pointInPolygon(area.points, wx, wy)));
    if (hit) onSelect(hit.formKey);
  };

  const onPointerMove = (e: React.PointerEvent<SVGSVGElement>) => {
    if (!drag) return;
    const [wx, wy] = toWorld(view, ...local(e));
    const points = moveVertex(drag.points, drag.vertex, [Math.round(wx), Math.round(wy)]);
    setDrag({ ...drag, points });
    onPreview(drag.area, points);
  };

  const onPointerUp = () => {
    if (!drag) return;
    const finished = drag;
    setDrag(null);
    if (JSON.stringify(finished.points) !== JSON.stringify(finished.original)) onCommit(finished.area, finished.points);
  };

  const onContextMenu = (e: React.MouseEvent<SVGSVGElement>) => {
    const selected = shown.find(region => region.formKey === selectedKey);
    if (!selected) return;
    const [px, py] = local(e);
    for (let area = 0; area < selected.areas.length; area++) {
      const points = selected.areas[area].points;
      const vertex = nearestVertex(view, points, px, py, HIT_RADIUS);
      if (vertex === null) continue;
      e.preventDefault();
      const next = removeVertex(points, vertex);
      if (next !== points) onCommit(area, next);
      return;
    }
  };

  return (
    <svg
      ref={svg}
      className="region-map"
      viewBox={`0 0 ${WIDTH} ${HEIGHT}`}
      role="img"
      aria-label="Region areas on the worldspace cell grid"
      onPointerDown={onPointerDown}
      onPointerMove={onPointerMove}
      onPointerUp={onPointerUp}
      onContextMenu={onContextMenu}
    >
      {grid.xs.map(x => {
        const sx = toScreen(view, x, 0)[0];
        return <line key={`x${x}`} className="region-grid" x1={sx} x2={sx} y1={0} y2={HEIGHT} />;
      })}
      {grid.ys.map(y => {
        const sy = toScreen(view, 0, y)[1];
        return <line key={`y${y}`} className="region-grid" x1={0} x2={WIDTH} y1={sy} y2={sy} />;
      })}
      {shown.map(region => region.areas.map((area, index) => (
        <polygon
          key={`${region.formKey}:${index}`}
          className={`region-area${region.formKey === selectedKey ? ' selected' : ''}`}
          points={path(area.points)}
          style={{ fill: colorCss(region.mapColor), stroke: colorCss(region.mapColor) }}
        />
      )))}
      {shown.filter(region => region.formKey === selectedKey).map(region => region.areas.map((area, index) => (
        area.points.map(([x, y], vertex) => {
          const [sx, sy] = toScreen(view, x, y);
          return <circle key={`${index}:${vertex}`} className="region-vertex" cx={sx} cy={sy} r={4} />;
        })
      )))}
      <text className="region-scale" x={8} y={HEIGHT - 8}>{`grid line = ${CELL_SIZE} units (one cell), north is up`}</text>
    </svg>
  );
}
