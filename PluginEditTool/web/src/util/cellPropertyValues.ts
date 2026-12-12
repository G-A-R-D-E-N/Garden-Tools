import type { CellPropertyValue } from '../core/backend';

export const propertyText = (value: CellPropertyValue | undefined): string => {
  if (value === undefined || value === null) return '';
  return Array.isArray(value) ? value.join(' ') : String(value);
};

export const tokens = (text: string): string[] => text.split(/[\s,]+/).filter(t => t !== '');

export type ParsedValue = { value: CellPropertyValue } | { error: string };

export const parseNumberText = (text: string, list: boolean): ParsedValue => {
  const numbers = list ? tokens(text).map(Number) : [Number(text)];
  if (numbers.length === 0 || !numbers.every(Number.isFinite)) return { error: 'Enter numbers only' };
  return { value: list ? numbers : numbers[0] };
};

export type Rgb = [number, number, number];

export const tripletText = (value: readonly number[] | null | undefined): string =>
  value && value.length === 3 ? value.join(' ') : '';

export function parseTriplet(text: string): Rgb | null {
  const parts = tokens(text);
  if (parts.length !== 3) return null;
  const channels = parts.map(Number);
  return channels.every(c => Number.isInteger(c) && c >= 0 && c <= 255)
    ? [channels[0], channels[1], channels[2]]
    : null;
}

export const rgbToHex = ([r, g, b]: Rgb): string =>
  '#' + [r, g, b].map(c => c.toString(16).padStart(2, '0')).join('');

export const hexToRgb = (hex: string): Rgb =>
  [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16)) as Rgb;

export interface CellFlag {
  bit: number;
  label: string;
  locked?: boolean;
}

export const CELL_FLAGS: CellFlag[] = [
  { bit: 0x0001, label: 'Interior', locked: true },
  { bit: 0x0002, label: 'Has water' },
  { bit: 0x0004, label: "Can't travel from here" },
  { bit: 0x0008, label: 'No LOD water' },
  { bit: 0x0020, label: 'Public area' },
  { bit: 0x0040, label: 'Hand changed' },
  { bit: 0x0080, label: 'Show sky' },
  { bit: 0x0100, label: 'Use sky lighting' },
  { bit: 0x0400, label: 'Hidden from interior cell list' },
  { bit: 0x0800, label: 'Sunlight shadows' },
  { bit: 0x1000, label: 'Distant LOD only' },
  { bit: 0x2000, label: "Player followers can't travel here" },
];

export const RECORD_FLAGS: CellFlag[] = [
  { bit: 0x00000080, label: 'No previs' },
  { bit: 0x00000400, label: 'Persistent', locked: true },
  { bit: 0x00020000, label: 'Off limits' },
  { bit: 0x00080000, label: "Can't wait" },
];

export const LIGHTING_INHERIT_FLAGS: CellFlag[] = [
  { bit: 0x0001, label: 'Inherit ambient color' },
  { bit: 0x0002, label: 'Inherit directional color' },
  { bit: 0x0004, label: 'Inherit fog color' },
  { bit: 0x0008, label: 'Inherit fog near' },
  { bit: 0x0010, label: 'Inherit fog far' },
  { bit: 0x0020, label: 'Inherit directional rotation' },
  { bit: 0x0040, label: 'Inherit directional fade' },
  { bit: 0x0080, label: 'Inherit clip distance' },
  { bit: 0x0100, label: 'Inherit fog power' },
  { bit: 0x0200, label: 'Inherit fog max' },
  { bit: 0x0400, label: 'Inherit light fade distances' },
];

export const FLAGS_MAX = 0xffff;
export const FLAGS32_MAX = 0xffffffff;
const KNOWN_MASK = CELL_FLAGS.reduce((mask, f) => mask | f.bit, 0);

export const hasFlag = (value: number, bit: number): boolean => (value & bit) !== 0;

export const setFlag = (value: number, bit: number, on: boolean, max: number = FLAGS_MAX): number =>
  ((on ? value | bit : value & ~bit) & max) >>> 0;

export const unknownFlagBits = (value: number): number => value & ~KNOWN_MASK & FLAGS_MAX;

export const withUnknownBits = (value: number, unknown: number): number =>
  ((value & KNOWN_MASK) | (unknown & ~KNOWN_MASK)) & FLAGS_MAX;
