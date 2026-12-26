export interface Curve {
  min: number;
  max: number;
  lines: { name: string; points: string }[];
}

const MIN_SPAN = 1e-3;

function sameHemisphere(values: number[], frames: number, size: number): number[] {
  const out = values.slice(0, frames * size);
  for (let frame = 1; frame < frames; ++frame) {
    let dot = 0;
    for (let at = 0; at < size; ++at) dot += out[(frame - 1) * size + at] * out[frame * size + at];
    if (dot >= 0) continue;
    for (let at = 0; at < size; ++at) out[frame * size + at] = -out[frame * size + at];
  }
  return out;
}

export function curveSet(values: number[], frames: number, names: string[],
                         box: { width: number; height: number }, rotation = false): Curve {
  const size = names.length;
  const used = rotation ? sameHemisphere(values, frames, size) : values.slice(0, frames * size);
  const min = used.reduce((low, value) => Math.min(low, value), Infinity);
  const max = used.reduce((high, value) => Math.max(high, value), -Infinity);
  const span = Math.max(max - min, MIN_SPAN);
  const floor = (min + max - span) / 2;
  const y = (value: number) => (box.height - ((value - floor) / span) * box.height).toFixed(2);
  const x = (frame: number) => ((frame / Math.max(frames - 1, 1)) * box.width).toFixed(2);
  const lines = names.map((name, at) => {
    const points = Array.from({ length: frames }, (_, frame) => `${x(frame)},${y(used[frame * size + at])}`);
    if (frames === 1) points.push(`${box.width.toFixed(2)},${y(used[at])}`);
    return { name, points: points.join(' ') };
  });
  return { min, max, lines };
}
