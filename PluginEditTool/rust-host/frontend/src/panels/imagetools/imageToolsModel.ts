import type { GradientStyle, ImageConvertOptions, ImageFilter, ImageFormat } from '../../core/backend';

export const FILTERS: ImageFilter[] = ['lanczos', 'bilinear', 'box', 'nearest'];
export const FORMATS: ImageFormat[] = ['auto', 'rgba8', 'bc1', 'bc3', 'bc4', 'bc5', 'bc7'];
export const PALETTE_FORMATS: ImageFormat[] = ['rgba8', 'auto', 'bc1', 'bc3', 'bc7'];
export const GRADIENT_STYLES: { id: GradientStyle; label: string }[] = [
  { id: 'shaded', label: 'Keep source shading' },
  { id: 'banded', label: 'Banded (flat per zone)' },
  { id: 'smooth', label: 'Smooth (blend zones)' },
];
export const formatLabel = (format: ImageFormat) => (format === 'auto' ? 'auto' : format.toUpperCase());
export const IMAGE_DIALOG_FILTER = 'Images (*.dds;*.png)|*.dds;*.png|All files|*.*';
export const ARCHIVE_DIALOG_FILTER = 'BA2 archive (*.ba2)|*.ba2|All files|*.*';
export const DDS_DIALOG_FILTER = 'DDS texture (*.dds)|*.dds|All files|*.*';
export const MAX_SIDE = 16384;
export const MAX_SCALE = 8;
const MAX_BATCH_SIZES = 8;

export interface ConvertValues {
  filter: ImageFilter;
  format: ImageFormat;
  mips: boolean;
  noUpscale: boolean;
  colours: string;
}

export const DEFAULT_CONVERT: ConvertValues = { filter: 'lanczos', format: 'auto', mips: true, noUpscale: false, colours: '' };

export function integerIn(text: string, low: number, high: number): number | undefined {
  const trimmed = text.trim();
  const value = Number(trimmed);
  return trimmed !== '' && Number.isInteger(value) && value >= low && value <= high ? value : undefined;
}

export const blankOrIntegerIn = (text: string, low: number, high: number) =>
  text.trim() === '' || integerIn(text, low, high) !== undefined;

export const parseList = (text: string) => text.split(',').map(part => part.trim()).filter(Boolean);

export function parseSizes(text: string): number[] | null {
  const parts = parseList(text);
  const sizes = parts.map(part => integerIn(part, 1, MAX_SIDE));
  if (parts.length === 0 || parts.length > MAX_BATCH_SIZES || sizes.includes(undefined)) return null;
  return sizes as number[];
}

export function convertOptions(values: ConvertValues): ImageConvertOptions {
  const colours = integerIn(values.colours, 2, 256);
  return {
    filter: values.filter,
    format: values.format,
    mips: values.mips,
    no_upscale: values.noUpscale,
    ...(colours === undefined ? {} : { colours }),
  };
}
