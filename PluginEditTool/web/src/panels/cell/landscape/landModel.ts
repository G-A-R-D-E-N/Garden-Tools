import type { LandPaintPayload } from '../../../core/hosts/cell';

export const LAND_GRID = 33;
export const LAND_VERTICES = LAND_GRID * LAND_GRID;
export const LAND_SPACING = 128;
export const LAND_CELL_SIZE = 4096;
export const ALPHA_GRID = 17;
export const ALPHA_CELLS = ALPHA_GRID * ALPHA_GRID;
export const QUADRANT_SPAN = 16;
export const TEXTURE_TILE = 1024;
export const TEXTURE_LIMIT = 6;
export const HEIGHT_STEP = 8;
export const COLOR_BYTES = LAND_VERTICES * 3;
export const QUADRANT_NAMES = ['South-west', 'South-east', 'North-west', 'North-east'] as const;

export interface LandscapeTexture { key: string; name: string }

export const hexToColor = (hex: string): [number, number, number] => {
  const value = /^#[0-9a-f]{6}$/i.test(hex) ? parseInt(hex.slice(1), 16) : 0xffffff;
  return [(value >> 16) & 255, (value >> 8) & 255, value & 255];
};

export interface LandLayer {
  base: boolean;
  quadrant: number;
  layer: number;
  texture: string | null;
  textureName: string;
  alpha: number[] | null;
}

export interface LandPaintData {
  cellFormKey: string;
  landFormKey: string;
  hasColors: boolean;
  colors: number[];
  layers: LandLayer[];
}


const isNumbers = (value: unknown, count?: number): value is number[] =>
  Array.isArray(value) && (count === undefined || value.length === count) && value.every(Number.isFinite);

export function parseLandPaint(raw: string): LandPaintData {
  const r = JSON.parse(raw) as Record<string, unknown> | null;
  if (typeof r !== 'object' || r === null || typeof r.cellFormKey !== 'string' || !Array.isArray(r.layers)) {
    throw new Error('unexpected landscape paint reply');
  }
  const hasColors = r.hasColors === true;
  if (hasColors && !isNumbers(r.colors, COLOR_BYTES)) throw new Error('unexpected landscape colour data');
  const layers = r.layers.map((item: Record<string, unknown>): LandLayer => {
    const quadrant = item.quadrant;
    if (typeof quadrant !== 'number' || !Number.isInteger(quadrant) || quadrant < 0 || quadrant > 3) {
      throw new Error('unexpected landscape layer quadrant');
    }
    const alpha = item.alpha === null || item.alpha === undefined ? null : item.alpha;
    if (alpha !== null && !isNumbers(alpha, ALPHA_CELLS)) throw new Error('unexpected landscape layer alpha');
    return {
      base: item.base === true,
      quadrant,
      layer: typeof item.layer === 'number' ? item.layer : 0,
      texture: typeof item.texture === 'string' ? item.texture : null,
      textureName: typeof item.textureName === 'string' ? item.textureName : '',
      alpha,
    };
  });
  return {
    cellFormKey: r.cellFormKey,
    landFormKey: typeof r.landFormKey === 'string' ? r.landFormKey : '',
    hasColors,
    colors: hasColors ? (r.colors as number[]) : new Array<number>(COLOR_BYTES).fill(255),
    layers,
  };
}

export function quadrantTextures(layers: readonly LandLayer[], quadrant: number): string[] {
  const seen = new Set<string>();
  for (const layer of layers) {
    if (layer.quadrant === quadrant && layer.texture !== null) seen.add(layer.texture);
  }
  return [...seen];
}

export interface QuadrantSlots {
  quadrant: number;
  name: string;
  used: number;
  limit: number;
  over: boolean;
  full: boolean;
  textures: { texture: string; name: string; base: boolean }[];
}

export function quadrantSlots(layers: readonly LandLayer[]): QuadrantSlots[] {
  return [0, 1, 2, 3].map(quadrant => {
    const textures: QuadrantSlots['textures'] = [];
    for (const layer of layers) {
      if (layer.quadrant !== quadrant || layer.texture === null) continue;
      if (textures.some(t => t.texture === layer.texture)) continue;
      textures.push({ texture: layer.texture, name: layer.textureName, base: layer.base });
    }
    const used = textures.length;
    return { quadrant, name: QUADRANT_NAMES[quadrant], used, limit: TEXTURE_LIMIT, over: used > TEXTURE_LIMIT, full: used >= TEXTURE_LIMIT, textures };
  });
}

export function canAddTexture(layers: readonly LandLayer[], quadrant: number, texture: string): boolean {
  const present = quadrantTextures(layers, quadrant);
  return present.includes(texture) || present.length < TEXTURE_LIMIT;
}

export function paintPayload(data: LandPaintData, parts: { colors?: boolean; layers?: boolean }): LandPaintPayload {
  const payload: LandPaintPayload = {};
  if (parts.colors) payload.colors = data.colors.map(value => Math.max(0, Math.min(255, Math.round(value))));
  if (parts.layers) {
    payload.layers = data.layers.map(layer => ({
      base: layer.base,
      quadrant: layer.quadrant,
      layer: layer.layer,
      texture: layer.texture,
      ...(layer.base || layer.alpha === null ? {} : { alpha: layer.alpha }),
    }));
  }
  return payload;
}

export function textureTint(texture: string): [number, number, number] {
  let hash = 2166136261;
  for (let i = 0; i < texture.length; i += 1) hash = Math.imul(hash ^ texture.charCodeAt(i), 16777619) >>> 0;
  const hue = (hash % 360) / 360;
  const f = (n: number) => {
    const k = (n + hue * 12) % 12;
    return 0.62 - 0.32 * Math.max(-1, Math.min(k - 3, 9 - k, 1));
  };
  return [f(0), f(8), f(4)];
}
