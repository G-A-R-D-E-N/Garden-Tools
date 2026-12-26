import {
  ALPHA_CELLS, ALPHA_GRID, HEIGHT_STEP, LAND_GRID, LAND_SPACING, LAND_VERTICES, QUADRANT_SPAN,
  canAddTexture, textureTint, type LandLayer,
} from './landModel';

export type HeightTool = 'raise' | 'lower' | 'flatten' | 'smooth';
export type PaintTool = 'texture' | 'color';
export type LandTool = HeightTool | PaintTool;

export interface Brush {
  radius: number;
  falloff: number;
  strength: number;
}

export interface Spot {
  x: number;
  y: number;
}

export const TOOLS: { id: LandTool; label: string }[] = [
  { id: 'raise', label: 'Raise' },
  { id: 'lower', label: 'Lower' },
  { id: 'flatten', label: 'Flatten' },
  { id: 'smooth', label: 'Smooth' },
  { id: 'texture', label: 'Paint texture' },
  { id: 'color', label: 'Paint colour' },
];

export const HEIGHT_RATE = 48;
export const MAX_STEP = 127;
export const MIN_STEP = -128;
const ALPHA_FLOOR = 1 / 255;

export const isHeightTool = (tool: LandTool): tool is HeightTool =>
  tool === 'raise' || tool === 'lower' || tool === 'flatten' || tool === 'smooth';

export function brushWeight(distance: number, brush: Brush): number {
  if (brush.radius <= 0 || distance >= brush.radius) return 0;
  const soft = brush.radius * Math.min(1, Math.max(0, brush.falloff));
  if (soft <= 0 || distance <= brush.radius - soft) return 1;
  const t = (brush.radius - distance) / soft;
  return t * t * (3 - 2 * t);
}

export const vertexSpot = (column: number, row: number): Spot => ({ x: column * LAND_SPACING, y: row * LAND_SPACING });

// Halves round away from zero, as std::round does.
const awayRound = (value: number) => Math.sign(value) * Math.round(Math.abs(value)) + 0;

export function snapHeight(height: number): number {
  return awayRound(height / HEIGHT_STEP) * HEIGHT_STEP;
}

export function snapHeights(work: readonly number[]): number[] {
  return work.map(snapHeight);
}

// Constraint: must match make_land_heightmap, which can rebase the VHGT offset, so only neighbouring steps are limited.
export function stepsRepresentable(heights: readonly number[]): boolean {
  let rowStart = awayRound(heights[0] / HEIGHT_STEP);
  for (let row = 0; row < LAND_GRID; row += 1) {
    let previous = rowStart;
    for (let column = 0; column < LAND_GRID; column += 1) {
      const total = awayRound(heights[row * LAND_GRID + column] / HEIGHT_STEP);
      const delta = total - previous;
      if (delta < MIN_STEP || delta > MAX_STEP) return false;
      previous = total;
      if (column === 0) rowStart = total;
    }
  }
  return true;
}

function eachInReach(spot: Spot, brush: Brush, visit: (column: number, row: number, weight: number) => void): void {
  const reach = Math.ceil(brush.radius / LAND_SPACING);
  const centreColumn = Math.round(spot.x / LAND_SPACING);
  const centreRow = Math.round(spot.y / LAND_SPACING);
  for (let row = Math.max(0, centreRow - reach); row <= Math.min(LAND_GRID - 1, centreRow + reach); row += 1) {
    for (let column = Math.max(0, centreColumn - reach); column <= Math.min(LAND_GRID - 1, centreColumn + reach); column += 1) {
      const weight = brushWeight(Math.hypot(column * LAND_SPACING - spot.x, row * LAND_SPACING - spot.y), brush);
      if (weight > 0) visit(column, row, weight);
    }
  }
}

export function applyHeightBrush(work: number[], tool: HeightTool, spot: Spot, brush: Brush, target: number): boolean {
  const before = work.slice();
  const strength = Math.min(1, Math.max(0, brush.strength));
  eachInReach(spot, brush, (column, row, weight) => {
    const at = row * LAND_GRID + column;
    if (tool === 'raise') work[at] = before[at] + HEIGHT_RATE * strength * weight;
    else if (tool === 'lower') work[at] = before[at] - HEIGHT_RATE * strength * weight;
    else if (tool === 'flatten') work[at] += (target - before[at]) * strength * weight;
    else {
      let sum = 0;
      let count = 0;
      for (let dy = -1; dy <= 1; dy += 1) {
        for (let dx = -1; dx <= 1; dx += 1) {
          const c = column + dx;
          const r = row + dy;
          if (c < 0 || r < 0 || c >= LAND_GRID || r >= LAND_GRID) continue;
          sum += before[r * LAND_GRID + c];
          count += 1;
        }
      }
      work[at] += (sum / count - before[at]) * strength * weight;
    }
  });
  return work.some((value, index) => value !== before[index]);
}

export function heightAt(work: readonly number[], spot: Spot): number {
  const column = Math.min(LAND_GRID - 1, Math.max(0, Math.round(spot.x / LAND_SPACING)));
  const row = Math.min(LAND_GRID - 1, Math.max(0, Math.round(spot.y / LAND_SPACING)));
  return work[row * LAND_GRID + column];
}

export function applyColorBrush(work: number[], color: readonly [number, number, number], spot: Spot, brush: Brush): boolean {
  let changed = false;
  const strength = Math.min(1, Math.max(0, brush.strength));
  eachInReach(spot, brush, (column, row, weight) => {
    const at = (row * LAND_GRID + column) * 3;
    for (let channel = 0; channel < 3; channel += 1) {
      const next = work[at + channel] + (color[channel] - work[at + channel]) * strength * weight;
      if (next !== work[at + channel]) changed = true;
      work[at + channel] = next;
    }
  });
  return changed;
}

export function quadrantsAt(column: number, row: number): { quadrant: number; cell: number }[] {
  const out: { quadrant: number; cell: number }[] = [];
  for (let quadrantRow = 0; quadrantRow < 2; quadrantRow += 1) {
    for (let quadrantColumn = 0; quadrantColumn < 2; quadrantColumn += 1) {
      const localColumn = column - quadrantColumn * QUADRANT_SPAN;
      const localRow = row - quadrantRow * QUADRANT_SPAN;
      if (localColumn < 0 || localRow < 0 || localColumn >= ALPHA_GRID || localRow >= ALPHA_GRID) continue;
      out.push({ quadrant: quadrantRow * 2 + quadrantColumn, cell: localRow * ALPHA_GRID + localColumn });
    }
  }
  return out;
}

export interface TexturePaintResult {
  layers: LandLayer[];
  changed: boolean;
  blocked: number[];
}

function emptyAlpha(): number[] {
  return new Array<number>(ALPHA_CELLS).fill(0);
}

export function paintTexture(
  layers: readonly LandLayer[], texture: string, textureName: string, spot: Spot, brush: Brush,
): TexturePaintResult {
  const next: LandLayer[] = layers.map(layer => ({ ...layer, alpha: layer.alpha === null ? null : layer.alpha.slice() }));
  const blocked = new Set<number>();
  const strength = Math.min(1, Math.max(0, brush.strength));
  let changed = false;
  eachInReach(spot, brush, (column, row, weight) => {
    const amount = strength * weight;
    for (const { quadrant, cell } of quadrantsAt(column, row)) {
      const ofQuadrant = next.filter(layer => layer.quadrant === quadrant && !layer.base && layer.alpha !== null);
      const base = next.find(layer => layer.quadrant === quadrant && layer.base);
      let own = ofQuadrant.find(layer => layer.texture === texture);
      if (own === undefined && base?.texture !== texture) {
        if (!canAddTexture(next, quadrant, texture)) {
          blocked.add(quadrant);
          continue;
        }
        const order = ofQuadrant.reduce((top, layer) => Math.max(top, layer.layer + 1), 0);
        own = { base: false, quadrant, layer: order, texture, textureName, alpha: emptyAlpha() };
        next.push(own);
        ofQuadrant.push(own);
      }
      for (const layer of ofQuadrant) {
        const alpha = layer.alpha as number[];
        const was = alpha[cell];
        alpha[cell] = layer === own ? was + (1 - was) * amount : was * (1 - amount);
        if (alpha[cell] < ALPHA_FLOOR) alpha[cell] = 0;
        if (alpha[cell] !== was) changed = true;
      }
    }
  });
  const kept = next.filter(layer => layer.base || (layer.alpha !== null && layer.alpha.some(value => value > 0)));
  return { layers: kept, changed: changed || kept.length !== next.length, blocked: [...blocked].sort() };
}

export function displayColors(layers: readonly LandLayer[], colors: readonly number[]): number[] {
  const out = new Array<number>(LAND_VERTICES * 3).fill(0);
  const tint = new Map<string, [number, number, number]>();
  const tintOf = (texture: string | null) => {
    if (texture === null) return [0.5, 0.5, 0.5] as [number, number, number];
    let value = tint.get(texture);
    if (value === undefined) {
      value = textureTint(texture);
      tint.set(texture, value);
    }
    return value;
  };
  for (let row = 0; row < LAND_GRID; row += 1) {
    for (let column = 0; column < LAND_GRID; column += 1) {
      const sum = [0, 0, 0];
      const places = quadrantsAt(column, row);
      for (const { quadrant, cell } of places) {
        let remaining = 1;
        for (const layer of layers) {
          if (layer.quadrant !== quadrant || layer.base || layer.alpha === null) continue;
          const weight = Math.min(remaining, layer.alpha[cell]);
          remaining -= weight;
          const tone = tintOf(layer.texture);
          for (let channel = 0; channel < 3; channel += 1) sum[channel] += tone[channel] * weight;
        }
        const ground = tintOf(layers.find(layer => layer.quadrant === quadrant && layer.base)?.texture ?? null);
        for (let channel = 0; channel < 3; channel += 1) sum[channel] += ground[channel] * remaining;
      }
      const at = (row * LAND_GRID + column) * 3;
      for (let channel = 0; channel < 3; channel += 1) {
        out[at + channel] = Math.min(1, (sum[channel] / places.length) * (colors[at + channel] / 255) * 1.6);
      }
    }
  }
  return out;
}
