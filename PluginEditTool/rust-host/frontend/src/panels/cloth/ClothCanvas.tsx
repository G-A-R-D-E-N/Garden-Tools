import { useEffect, useMemo, useRef, useState, type MouseEvent } from 'react';
import { fitCamera, pickWithin, project, type Camera } from './clothCamera';
import type { Collidable, Point, SimCloth } from './clothClient';

export type BrushMode = 'select' | 'erase' | 'pin' | 'unpin';

const WIDTH = 720;
const HEIGHT = 640;

interface Props {
  cloth: SimCloth;
  collidables: Collidable[];
  frame: Point[] | null;
  selected: ReadonlySet<number>;
  mode: BrushMode;
  brushRadius: number;
  disabled?: boolean;
  onStroke: (indices: number[]) => void;
}

function draw(context: CanvasRenderingContext2D, props: Props, camera: Camera, screen: Point[], stroke: ReadonlySet<number>) {
  const { cloth, collidables, selected } = props;
  context.clearRect(0, 0, camera.width, camera.height);
  context.lineCap = 'round';
  context.strokeStyle = 'rgba(120, 160, 220, 0.35)';
  for (const number of cloth.collidables) {
    const capsule = collidables[number];
    if (!capsule?.worldStart || !capsule.worldEnd) continue;
    const a = project(capsule.worldStart, camera);
    const b = project(capsule.worldEnd, camera);
    context.lineWidth = Math.max(2, ((capsule.radius ?? 0) + (capsule.endRadius ?? 0)) * camera.scale);
    context.beginPath();
    context.moveTo(a[0], a[1]);
    context.lineTo(b[0], b[1]);
    context.stroke();
  }
  context.lineWidth = 1;
  context.strokeStyle = 'rgba(200, 210, 220, 0.45)';
  context.beginPath();
  for (const set of cloth.sets) {
    if (set.class !== 'hclStandardLinkConstraintSet') continue;
    for (const [a, b] of set.links) {
      if (!screen[a] || !screen[b]) continue;
      context.moveTo(screen[a][0], screen[a][1]);
      context.lineTo(screen[b][0], screen[b][1]);
    }
  }
  context.stroke();
  screen.forEach((p, index) => {
    context.fillStyle = cloth.particles[index]?.fixed ? '#e8a33d' : '#4ec9b0';
    context.beginPath();
    context.arc(p[0], p[1], 3.5, 0, Math.PI * 2);
    context.fill();
    if (!selected.has(index) && !stroke.has(index)) return;
    context.strokeStyle = '#ffffff';
    context.lineWidth = 1.5;
    context.beginPath();
    context.arc(p[0], p[1], 6, 0, Math.PI * 2);
    context.stroke();
  });
}

export default function ClothCanvas(props: Props) {
  const { cloth, frame, brushRadius, disabled, onStroke } = props;
  const canvas = useRef<HTMLCanvasElement>(null);
  const [yaw, setYaw] = useState(0);
  const [pitch, setPitch] = useState(0);
  const [stroke, setStroke] = useState<ReadonlySet<number> | null>(null);
  const turning = useRef<{ x: number; y: number } | null>(null);

  const rest = useMemo(() => cloth.particles.map(particle => particle.p), [cloth]);
  const camera = useMemo(() => fitCamera(rest, WIDTH, HEIGHT, yaw, pitch), [rest, yaw, pitch]);
  const screen = useMemo(() => (frame ?? rest).map(p => project(p, camera)), [frame, rest, camera]);

  useEffect(() => {
    const context = canvas.current?.getContext('2d');
    if (context) draw(context, props, camera, screen, stroke ?? new Set());
  });

  const at = (event: MouseEvent<HTMLCanvasElement>) => {
    const rect = event.currentTarget.getBoundingClientRect();
    return {
      x: (event.clientX - rect.left) * (WIDTH / (rect.width || WIDTH)),
      y: (event.clientY - rect.top) * (HEIGHT / (rect.height || HEIGHT)),
    };
  };
  const paint = (event: MouseEvent<HTMLCanvasElement>, base: ReadonlySet<number>) => {
    const { x, y } = at(event);
    setStroke(new Set([...base, ...pickWithin(screen, x, y, brushRadius)]));
  };
  const down = (event: MouseEvent<HTMLCanvasElement>) => {
    if (event.button === 2 || event.shiftKey) turning.current = at(event);
    else if (!frame && !disabled) paint(event, new Set());
  };
  const move = (event: MouseEvent<HTMLCanvasElement>) => {
    const from = turning.current;
    if (from) {
      const to = at(event);
      setYaw(value => value + (to.x - from.x) * 0.01);
      setPitch(value => Math.max(-1.5, Math.min(1.5, value + (to.y - from.y) * 0.01)));
      turning.current = to;
    } else if (stroke && !disabled) paint(event, stroke);
  };
  const up = () => {
    turning.current = null;
    if (stroke?.size && !disabled) onStroke([...stroke]);
    setStroke(null);
  };

  return (
    <div className="cloth-view">
      <canvas ref={canvas} width={WIDTH} height={HEIGHT} aria-label="Cloth particles"
              aria-disabled={disabled || undefined}
              style={disabled ? { opacity: 0.65, cursor: 'wait' } : undefined}
              onMouseDown={down} onMouseMove={move} onMouseUp={up} onMouseLeave={up}
              onContextMenu={event => event.preventDefault()} />
      <label className="cloth-field">Turn
        <input type="range" min={-180} max={180} value={Math.round(yaw * 180 / Math.PI)}
               onChange={event => setYaw(Number(event.target.value) * Math.PI / 180)} />
      </label>
    </div>
  );
}
