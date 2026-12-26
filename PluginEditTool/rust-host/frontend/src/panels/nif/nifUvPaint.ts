import { edgeKey, type UvView } from '../../util/uvMath';

export type Rect = { x0: number; y0: number; x1: number; y1: number };
export type Paint = {
  w: number;
  h: number;
  view: UvView;
  tris: number[];
  uvs: number[];
  sel: ReadonlySet<number>;
  box: Rect | null;
  tex: HTMLImageElement | undefined;
  label: string;
  faces: number[];
  vis: ReadonlySet<number>;
  hidden: ReadonlySet<number>;
  stretch: number[] | null;
  seams: ReadonlySet<number>;
  pins: ReadonlySet<number>;
};

const BG = '#17181c';
const ORANGE = '#ff9800';

function checker(ctx: CanvasRenderingContext2D, x0: number, y0: number, s: number) {
  const c = s / 8;
  for (let i = 0; i < 8; i++) for (let j = 0; j < 8; j++) {
    ctx.fillStyle = (i + j) % 2 ? '#2a2c33' : '#23252b';
    ctx.fillRect(x0 + i * c, y0 + j * c, c, c);
  }
}

function grid(ctx: CanvasRenderingContext2D, p: Paint) {
  const { scale: s, px, py } = p.view;
  let step = 0.125;
  while (step * s < 12) step *= 2;
  while (step * s > 96) step /= 2;
  ctx.beginPath();
  for (let u = Math.floor(-px / s / step) * step; u * s + px <= p.w; u += step) {
    ctx.moveTo(u * s + px, 0); ctx.lineTo(u * s + px, p.h);
  }
  for (let v = Math.floor(-py / s / step) * step; v * s + py <= p.h; v += step) {
    ctx.moveTo(0, v * s + py); ctx.lineTo(p.w, v * s + py);
  }
  ctx.strokeStyle = 'rgba(255,255,255,0.07)';
  ctx.stroke();
}

export function paint(ctx: CanvasRenderingContext2D, p: Paint) {
  const { scale: s, px, py } = p.view;
  const X = (u: number) => u * s + px;
  const Y = (v: number) => v * s + py;
  ctx.fillStyle = BG;
  ctx.fillRect(0, 0, p.w, p.h);
  if (p.tex) ctx.drawImage(p.tex, px, py, s, s);
  else checker(ctx, px, py, s);
  grid(ctx, p);
  ctx.strokeStyle = '#00a8a8';
  ctx.strokeRect(px, py, s, s);
  if (p.stretch) {
    for (let f = 0; 3 * f + 2 < p.tris.length; f++) {
      if (p.hidden.has(f)) continue;
      const a = p.tris[3 * f], b = p.tris[3 * f + 1], c = p.tris[3 * f + 2];
      ctx.beginPath();
      ctx.moveTo(X(p.uvs[2 * a]), Y(p.uvs[2 * a + 1]));
      ctx.lineTo(X(p.uvs[2 * b]), Y(p.uvs[2 * b + 1]));
      ctx.lineTo(X(p.uvs[2 * c]), Y(p.uvs[2 * c + 1]));
      ctx.closePath();
      ctx.fillStyle = `hsla(${120 - 120 * p.stretch[f]}, 70%, 45%, 0.45)`;
      ctx.fill();
    }
  }
  ctx.beginPath();
  for (const f of p.faces) {
    const a = p.tris[3 * f], b = p.tris[3 * f + 1], c = p.tris[3 * f + 2];
    ctx.moveTo(X(p.uvs[2 * a]), Y(p.uvs[2 * a + 1]));
    ctx.lineTo(X(p.uvs[2 * b]), Y(p.uvs[2 * b + 1]));
    ctx.lineTo(X(p.uvs[2 * c]), Y(p.uvs[2 * c + 1]));
    ctx.closePath();
  }
  ctx.fillStyle = 'rgba(255,152,0,0.25)';
  ctx.fill();
  const edges = (keep: (a: number, b: number) => boolean, color: string, width: number) => {
    ctx.beginPath();
    for (let f = 0; 3 * f + 2 < p.tris.length; f++) {
      if (p.hidden.has(f)) continue;
      for (let e = 0; e < 3; e++) {
        const a = p.tris[3 * f + e], b = p.tris[3 * f + ((e + 1) % 3)];
        if (!keep(a, b)) continue;
        ctx.moveTo(X(p.uvs[2 * a]), Y(p.uvs[2 * a + 1]));
        ctx.lineTo(X(p.uvs[2 * b]), Y(p.uvs[2 * b + 1]));
      }
    }
    ctx.strokeStyle = color;
    ctx.lineWidth = width;
    ctx.stroke();
  };
  edges(() => true, 'rgba(170,215,235,0.45)', 1);
  edges((a, b) => p.sel.has(a) && p.sel.has(b), ORANGE, 2);
  edges((a, b) => p.seams.has(edgeKey(a, b)), '#ff3b3b', 2);
  for (let i = 0; 2 * i + 1 < p.uvs.length; i++) {
    if (!p.vis.has(i)) continue;
    ctx.fillStyle = p.pins.has(i) ? '#00b0ff' : p.sel.has(i) ? ORANGE : '#e6e8eb';
    ctx.fillRect(X(p.uvs[2 * i]) - 2.5, Y(p.uvs[2 * i + 1]) - 2.5, 5, 5);
  }
  ctx.lineWidth = 1;
  if (p.box) {
    const { x0, y0, x1, y1 } = p.box;
    ctx.setLineDash([4, 3]);
    ctx.strokeStyle = ORANGE;
    ctx.strokeRect(Math.min(x0, x1), Math.min(y0, y1), Math.abs(x1 - x0), Math.abs(y1 - y0));
    ctx.setLineDash([]);
  }
  if (p.label) {
    ctx.fillStyle = '#e6e8eb';
    ctx.font = '12px sans-serif';
    ctx.fillText(p.label, 8, 16);
  }
}
