import { describe, expect, it } from 'vitest';
import { validWaterHeight } from './cellOverlays';

describe('validWaterHeight', () => {
  it('draws no water plane for a missing or non-finite height', () => {
    for (const value of [Number.NaN, Number.POSITIVE_INFINITY, Number.NEGATIVE_INFINITY, null, undefined]) {
      expect(validWaterHeight(value)).toBeNull();
    }
    expect(validWaterHeight(-12.5)).toBe(-12.5);
  });
});
