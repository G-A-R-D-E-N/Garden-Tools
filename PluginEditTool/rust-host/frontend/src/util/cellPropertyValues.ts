import type { CellPropertyValue } from '../core/backend';
import { fo4SchemaTables, isCellFlagsSchemaLoaded } from '../core/fo4Schema';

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

export const CELL_FLAGS: CellFlag[] = fo4SchemaTables.cellFlags;

export const RECORD_FLAGS: CellFlag[] = fo4SchemaTables.cellRecordFlags;

export const LIGHTING_INHERIT_FLAGS: CellFlag[] = fo4SchemaTables.cellLightingInheritFlags;

export const FLAGS_MAX = 0xffff;
export const FLAGS32_MAX = 0xffffffff;
const knownMask = (): number => CELL_FLAGS.reduce((mask, f) => mask | f.bit, 0);

export const hasFlag = (value: number, bit: number): boolean => (value & bit) !== 0;

export const setFlag = (value: number, bit: number, on: boolean, max: number = FLAGS_MAX): number =>
  ((on ? value | bit : value & ~bit) & max) >>> 0;

export const unknownFlagBits = (value: number): number =>
  isCellFlagsSchemaLoaded() ? value & ~knownMask() & FLAGS_MAX : 0;

export const withUnknownBits = (value: number, unknown: number): number => {
  if (!isCellFlagsSchemaLoaded()) return value & FLAGS_MAX;
  const mask = knownMask();
  return ((value & mask) | (unknown & ~mask)) & FLAGS_MAX;
};
