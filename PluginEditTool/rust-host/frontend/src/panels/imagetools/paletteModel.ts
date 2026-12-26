import type {
  GradientStyle, ImageFormat, PaletteRequest, PaletteVariantSpec, PaletteZoneEdit,
} from '../../core/backend';
import { integerIn } from './imageToolsModel';

export const MAX_ZONES = 16;
export const MAX_VARIANTS = 31;
export const PREVIEW_SIZE = 384;
export const GRADIENT_WIDTHS = ['64', '128', '256', '512', '1024', '2048'];

// Invariant: same order as fo4::texture::zone_display_colour, so the swatches match the zone preview.
export const ZONE_COLOURS = [
  '#e6194b', '#3cb44b', '#ffe119', '#0082c8', '#f58230', '#911eb4', '#46f0f0', '#f032e6',
  '#d2f53c', '#fabed4', '#008080', '#dcbeff', '#aa6e28', '#fffac8', '#800000', '#000080',
];

export interface Point {
  x: number;
  y: number;
}

export interface Brush {
  op: PaletteZoneEdit['op'];
  zone: number;
  radius: number;
  tolerance: number;
}

export interface PaletteForm {
  input: string;
  archive: string;
  manual: boolean;
  zones: string;
  merge: string;
  gradientWidth: string;
  rowHeight: string;
  style: GradientStyle;
  remapFormat: ImageFormat;
  gradientFormat: ImageFormat;
}

export function mergeValue(text: string): number | undefined {
  const value = Number(text.trim());
  return text.trim() !== '' && value >= 0 && value <= 1 ? value : undefined;
}

export const paletteFormValid = (form: PaletteForm) =>
  form.input.trim() !== ''
  && (form.manual || (integerIn(form.zones, 1, MAX_ZONES) !== undefined && mergeValue(form.merge) !== undefined))
  && integerIn(form.rowHeight, 1, 64) !== undefined;

export const newVariant = (number: number): PaletteVariantSpec => ({
  name: `Variant ${number}`,
  colours: Array<string | null>(MAX_ZONES).fill(null),
});

export function paletteRequest(form: PaletteForm, strokes: PaletteZoneEdit[][], variants: PaletteVariantSpec[]): PaletteRequest {
  return {
    input: form.input.trim(),
    ...(form.archive.trim() ? { archive: form.archive.trim() } : {}),
    manual: form.manual,
    zones: integerIn(form.zones, 1, MAX_ZONES) ?? 4,
    merge: mergeValue(form.merge) ?? 0,
    edits: strokes.flat(),
    variants: variants.map((variant, index) => ({ name: variant.name.trim() || `Variant ${index + 1}`, colours: variant.colours })),
    gradient_width: integerIn(form.gradientWidth, 64, 2048) ?? 256,
    row_height: integerIn(form.rowHeight, 1, 64) ?? 4,
    gradient_style: form.style,
    remap_format: form.remapFormat,
    gradient_format: form.gradientFormat,
    preview_size: PREVIEW_SIZE,
  };
}

export function strokeSegment(from: Point, to: Point, step: number, width: number, height: number): Point[] {
  const longest = Math.max(width, height, 1);
  const distance = Math.hypot((to.x - from.x) * (width / longest), (to.y - from.y) * (height / longest));
  if (step <= 0 || distance < step) return [];
  const count = Math.ceil(distance / step);
  return Array.from({ length: count }, (_, index) => {
    const t = (index + 1) / count;
    return { x: from.x + (to.x - from.x) * t, y: from.y + (to.y - from.y) * t };
  });
}

export const strokeEdits = (brush: Brush, points: Point[]): PaletteZoneEdit[] =>
  points.map(point => ({ ...brush, x: point.x, y: point.y }));
