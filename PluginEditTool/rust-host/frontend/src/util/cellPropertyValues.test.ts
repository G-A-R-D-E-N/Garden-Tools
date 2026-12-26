import { afterEach, describe, expect, it } from 'vitest';
import editorSchemas from '../../../../../Radicle/schema/fallout4/editor_schemas.json';
import { resetFo4Schemas, setFo4Schemas, type Fo4SchemaTables } from '../core/fo4Schema';
import {
  CELL_FLAGS, hasFlag, hexToRgb, parseNumberText, parseTriplet, propertyText, rgbToHex, setFlag, tokens, tripletText,
  unknownFlagBits, withUnknownBits,
} from './cellPropertyValues';

describe('cell flag bitmask', () => {
  it('names each bit once and keeps the cell record flag values', () => {
    const bits = CELL_FLAGS.map(f => f.bit);
    expect(new Set(bits).size).toBe(bits.length);
    expect(CELL_FLAGS.find(f => f.label === 'Has water')?.bit).toBe(0x0002);
    expect(CELL_FLAGS.find(f => f.label === 'Public area')?.bit).toBe(0x0020);
    expect(CELL_FLAGS.find(f => f.locked)?.bit).toBe(0x0001);
  });

  it('setFlag turns one bit on or off and leaves the others alone', () => {
    expect(setFlag(3, 0x0020, true)).toBe(0x23);
    expect(setFlag(0x23, 0x0002, false)).toBe(0x21);
    expect(setFlag(3, 0x0002, true)).toBe(3);
    expect(setFlag(1, 0x0002, false)).toBe(1);
  });

  it('hasFlag reads a single bit', () => {
    expect(hasFlag(3, 0x0002)).toBe(true);
    expect(hasFlag(3, 0x0004)).toBe(false);
  });

  it('unknown bits are the ones no named flag covers', () => {
    expect(unknownFlagBits(3)).toBe(0);
    expect(unknownFlagBits(19)).toBe(0x10);
    expect(unknownFlagBits(0xffff)).toBe(0xc210);
  });

  afterEach(() => {
    setFo4Schemas(editorSchemas as Fo4SchemaTables);
  });

  it('withUnknownBits replaces only the unknown part and keeps named flags', () => {
    expect(withUnknownBits(3, 0x10)).toBe(19);
    expect(withUnknownBits(19, 0)).toBe(3);
    expect(withUnknownBits(0xffff, 0)).toBe(0x3def);
  });

  it('treats unknown bits as 0 and preserves named flags while the cell schema is unloaded', () => {
    resetFo4Schemas();
    expect(unknownFlagBits(0x0002)).toBe(0);
    expect(withUnknownBits(0x0002, 0)).toBe(0x0002);
    expect(withUnknownBits(0xffff, 0)).toBe(0xffff);
  });
});

describe('cell colour triplets', () => {
  it('formats the stored triplet with spaces', () => {
    expect(tripletText([52, 61, 65])).toBe('52 61 65');
    expect(tripletText(null)).toBe('');
  });

  it('parses spaced or comma-separated triplets of 0-255 integers', () => {
    expect(parseTriplet('52 61 65')).toEqual([52, 61, 65]);
    expect(parseTriplet('1, 2,3')).toEqual([1, 2, 3]);
    expect(parseTriplet('1 2')).toBeNull();
    expect(parseTriplet('1 2 300')).toBeNull();
    expect(parseTriplet('1 2 1.5')).toBeNull();
    expect(parseTriplet('a b c')).toBeNull();
    expect(parseTriplet('-1 2 3')).toBeNull();
    expect(parseTriplet('1 2 3 4')).toBeNull();
  });

  it('converts between the triplet and a colour input hex value', () => {
    expect(rgbToHex([52, 61, 65])).toBe('#343d41');
    expect(rgbToHex([0, 0, 0])).toBe('#000000');
    expect(hexToRgb('#ff8000')).toEqual([255, 128, 0]);
    expect(hexToRgb(rgbToHex([9, 200, 17]))).toEqual([9, 200, 17]);
  });
});

describe('cell property field text', () => {
  it('shows a missing value as an empty field and a list as space-separated numbers or links', () => {
    expect(propertyText(undefined)).toBe('');
    expect(propertyText(null)).toBe('');
    expect(propertyText(0)).toBe('0');
    expect(propertyText([1.5, -2, 0])).toBe('1.5 -2 0');
    expect(propertyText(['000B22:Fallout4.esm', '000B23:Fallout4.esm'])).toBe('000B22:Fallout4.esm 000B23:Fallout4.esm');
  });

  it('splits on any run of spaces and commas without producing empty tokens', () => {
    expect(tokens('  1,, 2\t3 ,')).toEqual(['1', '2', '3']);
    expect(tokens(' , ')).toEqual([]);
  });

  it('parses a single number as a number and a list field as an array', () => {
    expect(parseNumberText(' -12.5 ', false)).toEqual({ value: -12.5 });
    expect(parseNumberText('7', true)).toEqual({ value: [7] });
    expect(parseNumberText('1, 2 3', true)).toEqual({ value: [1, 2, 3] });
  });

  it('refuses text that would send a non-finite number or an empty list to the host', () => {
    const refused = { error: 'Enter numbers only' };
    expect(parseNumberText('12x', false)).toEqual(refused);
    expect(parseNumberText('1 2', false)).toEqual(refused);
    expect(parseNumberText('Infinity', false)).toEqual(refused);
    expect(parseNumberText('1 NaN 3', true)).toEqual(refused);
    expect(parseNumberText(', ,', true)).toEqual(refused);
  });
});
