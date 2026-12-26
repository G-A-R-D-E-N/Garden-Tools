import { describe, expect, it } from 'vitest';
import { parseCellLand, parseCellProperties, parseWorldProperties } from '../panels/cell/edit/cellValidate';

describe('cell edit reply validators', () => {
  it('accepts property replies with descriptors and values, and rejects malformed ones', () => {
    const props = parseCellProperties(JSON.stringify({ descriptors: [{ name: 'Flags' }], values: { Flags: 1 } }));
    expect(props.descriptors).toEqual([{ name: 'Flags' }]);
    expect(props.values).toEqual({ Flags: 1 });
    expect(parseWorldProperties(JSON.stringify({ descriptors: [], values: {} }))).toEqual({ descriptors: [], values: {} });
    expect(() => parseCellProperties('{')).toThrow();
    expect(() => parseCellProperties('[]')).toThrow('unexpected cell properties reply');
    expect(() => parseCellProperties('{"descriptors":[]}')).toThrow('unexpected cell properties reply');
    expect(() => parseWorldProperties('null')).toThrow('unexpected worldspace properties reply');
  });

  it('validates terrain heightmaps before returning them', () => {
    const land = parseCellLand(JSON.stringify({ offset: -2048, width: 2, height: 2, heights: [1, 2, 3, 4] }));
    expect(land.offset).toBe(-2048);
    expect(land.heights).toEqual([1, 2, 3, 4]);
    expect(() => parseCellLand(JSON.stringify({ offset: 0, width: 0, height: 2, heights: [] }))).toThrow('unexpected terrain reply');
    expect(() => parseCellLand(JSON.stringify({ offset: 0, width: 1.5, height: 2, heights: [1] }))).toThrow('unexpected terrain reply');
    expect(() => parseCellLand(JSON.stringify({ offset: 0, width: 2, height: 2, heights: [1, 'x'] }))).toThrow('unexpected terrain reply');
    expect(() => parseCellLand(JSON.stringify({ offset: 'zero', width: 2, height: 2, heights: [] }))).toThrow('unexpected terrain reply');
  });
});
