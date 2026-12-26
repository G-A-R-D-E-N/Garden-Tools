import { useRef, type MouseEvent } from 'react';
import { strokeSegment, type Point } from './paletteModel';

const clamp = (value: number) => Math.min(1, Math.max(0, value));

function pointAt(event: MouseEvent<HTMLImageElement>): Point | null {
  const rect = event.currentTarget.getBoundingClientRect();
  if (rect.width <= 0 || rect.height <= 0) return null;
  return { x: clamp((event.clientX - rect.left) / rect.width), y: clamp((event.clientY - rect.top) / rect.height) };
}

export default function PalettePaintImage({ src, label, width, height, radius, single, onStroke }: {
  src: string;
  label: string;
  width: number;
  height: number;
  radius: number;
  single: boolean;
  onStroke: (points: Point[]) => void;
}) {
  const stroke = useRef<Point[] | null>(null);

  const finish = () => {
    const points = stroke.current;
    stroke.current = null;
    if (points) onStroke(points);
  };

  const start = (event: MouseEvent<HTMLImageElement>) => {
    const point = pointAt(event);
    if (event.button !== 0 || !point) return;
    event.preventDefault();
    if (single) onStroke([point]);
    else stroke.current = [point];
  };

  const move = (event: MouseEvent<HTMLImageElement>) => {
    const points = stroke.current;
    const point = pointAt(event);
    if (!points || !point) return;
    points.push(...strokeSegment(points[points.length - 1], point, radius / 2, width, height));
  };

  return (
    <figure className="image-tools-figure">
      <img src={src} alt={label} draggable={false} className="image-tools-paint"
        onMouseDown={start} onMouseMove={move} onMouseUp={finish} onMouseLeave={finish} />
      <figcaption>{label}</figcaption>
    </figure>
  );
}
