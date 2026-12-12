import type { PlacementItem } from '../../../assetBrowser/placement/baseObjects';

export interface PaletteEntry { formKey: string; weight: number }
export interface Palette { name: string; entries: PaletteEntry[] }
export interface PaletteSettings {
  count: number; radius: number; spacing: number;
  scaleMin: number; scaleMax: number; yawMin: number; yawMax: number;
  slopeMin: number; slopeMax: number; alignToSlope: boolean; sink: number;
}
export type Point3 = { x: number; y: number; z: number };
export type GroundAt = (x: number, y: number) => number | null;
export type PalettePlacement = PlacementItem & { scale: number };
export interface PalettePlan { placements: PalettePlacement[]; skipped: number }

export const PALETTE_STORAGE_KEY = 'cellObjectPalettes';
export const MAX_PALETTE_PLACEMENTS = 200;
export const PALETTE_TYPES = 'STAT,SCOL,MSTT,TREE,FLOR,FURN,ACTI,CONT,MISC,LIGH';
export const DEFAULT_PALETTE_SETTINGS: PaletteSettings = {
  count: 10, radius: 512, spacing: 96, scaleMin: 0.9, scaleMax: 1.1, yawMin: 0, yawMax: 360,
  slopeMin: 0, slopeMax: 45, alignToSlope: false, sink: 0,
};

const SLOPE_STEP = 16;
const TRIES_PER_POINT = 30;
const DEG = Math.PI / 180;

function isEntry(value: unknown): value is PaletteEntry {
  const entry = value as PaletteEntry;
  return typeof entry?.formKey === 'string' && entry.formKey !== '' && Number.isFinite(entry.weight) && entry.weight > 0;
}

export function loadPalettes(storage: Pick<Storage, 'getItem'> = localStorage): Palette[] {
  try {
    const raw: unknown = JSON.parse(storage.getItem(PALETTE_STORAGE_KEY) ?? '[]');
    if (!Array.isArray(raw)) return [];
    return raw.filter((p): p is Palette => typeof p?.name === 'string' && p.name.trim() !== '' && Array.isArray(p.entries))
      .map(p => ({ name: p.name, entries: p.entries.filter(isEntry) }));
  } catch {
    return [];
  }
}

export function savePalettes(palettes: Palette[], storage: Pick<Storage, 'setItem'> = localStorage) {
  storage.setItem(PALETTE_STORAGE_KEY, JSON.stringify(palettes));
}

export function withPalette(palettes: Palette[], palette: Palette): Palette[] {
  const at = palettes.findIndex(p => p.name === palette.name);
  return at < 0 ? [...palettes, palette] : palettes.map((p, i) => (i === at ? palette : p));
}

export function validateSettings(s: PaletteSettings): string | null {
  const all = [s.count, s.radius, s.spacing, s.scaleMin, s.scaleMax, s.yawMin, s.yawMax, s.slopeMin, s.slopeMax, s.sink];
  if (all.some(n => !Number.isFinite(n))) return 'Every palette setting must be a number.';
  if (!Number.isInteger(s.count) || s.count < 1 || s.count > MAX_PALETTE_PLACEMENTS) return `Count must be a whole number from 1 to ${MAX_PALETTE_PLACEMENTS}.`;
  if (s.radius < 0 || s.spacing <= 0) return 'Radius must be 0 or more and spacing more than 0.';
  if (s.scaleMin <= 0 || s.scaleMax < s.scaleMin) return 'Scale needs a minimum above 0 and a maximum at least as large.';
  if (s.yawMax < s.yawMin || s.slopeMax < s.slopeMin) return 'Each range needs a maximum at least as large as its minimum.';
  if (s.slopeMin < 0 || s.slopeMax > 90) return 'Slope runs from 0 to 90 degrees.';
  return null;
}

function pickEntry(entries: PaletteEntry[], random: () => number): PaletteEntry {
  const total = entries.reduce((sum, e) => sum + e.weight, 0);
  let roll = random() * total;
  for (const entry of entries) {
    roll -= entry.weight;
    if (roll < 0) return entry;
  }
  return entries[entries.length - 1];
}

const between = (min: number, max: number, random: () => number) => min + (max - min) * random();

// Invariant: rx and ry turn the reference's up axis onto the surface normal under the viewer's XYZ order, and rz spins it about that axis.
export function surfaceAt(ground: GroundAt, x: number, y: number): { z: number; slope: number; rx: number; ry: number } | null {
  const z = ground(x, y);
  if (z === null) return null;
  const dx = ((ground(x + SLOPE_STEP, y) ?? z) - z) / SLOPE_STEP;
  const dy = ((ground(x, y + SLOPE_STEP) ?? z) - z) / SLOPE_STEP;
  const length = Math.hypot(dx, dy, 1);
  const n = { x: -dx / length, y: -dy / length, z: 1 / length };
  return { z, slope: Math.acos(n.z) / DEG, rx: Math.atan2(n.y, n.z), ry: -Math.asin(n.x) };
}

export function scatterPoints(centre: Point3, s: PaletteSettings, random: () => number): Point3[] {
  const points: Point3[] = [];
  for (let tries = 0; points.length < s.count && tries < s.count * TRIES_PER_POINT; tries++) {
    const angle = random() * Math.PI * 2;
    const distance = s.radius * Math.sqrt(random());
    const p = { x: centre.x + Math.cos(angle) * distance, y: centre.y + Math.sin(angle) * distance, z: centre.z };
    if (points.every(q => Math.hypot(q.x - p.x, q.y - p.y) >= s.spacing)) points.push(p);
  }
  return points;
}

// Requires: stroke holds the points the pointer passed over, in order; radius is half the width of the painted band.
export function strokePoints(stroke: Point3[], s: PaletteSettings, random: () => number): Point3[] {
  const points: Point3[] = [];
  const emit = (a: Point3, b: Point3, t: number) => {
    const length = Math.hypot(b.x - a.x, b.y - a.y);
    const side = length > 0 ? { x: -(b.y - a.y) / length, y: (b.x - a.x) / length } : { x: 0, y: 0 };
    const offset = between(-s.radius, s.radius, random);
    points.push({ x: a.x + (b.x - a.x) * t + side.x * offset, y: a.y + (b.y - a.y) * t + side.y * offset, z: a.z + (b.z - a.z) * t });
  };
  if (stroke.length === 0) return points;
  emit(stroke[0], stroke[1] ?? stroke[0], 0);
  let since = 0;
  for (let i = 1; i < stroke.length && points.length < MAX_PALETTE_PLACEMENTS; i++) {
    const a = stroke[i - 1];
    const b = stroke[i];
    const length = Math.hypot(b.x - a.x, b.y - a.y);
    let at = s.spacing - since;
    for (; at <= length && points.length < MAX_PALETTE_PLACEMENTS; at += s.spacing) emit(a, b, at / length);
    since = length - (at - s.spacing);
  }
  return points;
}

export function planPlacements(palette: Palette, points: Point3[], s: PaletteSettings, ground: GroundAt | null,
  random: () => number): PalettePlan {
  const placements: PalettePlacement[] = [];
  let skipped = 0;
  for (const p of points) {
    const surface = ground ? surfaceAt(ground, p.x, p.y) : null;
    if (ground && (!surface || surface.slope < s.slopeMin || surface.slope > s.slopeMax)) { skipped++; continue; }
    const tilt = surface && s.alignToSlope ? surface : { rx: 0, ry: 0 };
    placements.push({
      baseFormKey: pickEntry(palette.entries, random).formKey,
      transform: { x: p.x, y: p.y, z: (surface?.z ?? p.z) - s.sink, rx: tilt.rx, ry: tilt.ry, rz: between(s.yawMin, s.yawMax, random) * DEG },
      scale: Math.round(between(s.scaleMin, s.scaleMax, random) * 1000) / 1000,
    });
  }
  return { placements, skipped };
}
