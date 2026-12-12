import { describe, expect, it } from 'vitest';
import { loadOrderNames, sortMastersByLoadOrder } from './mastersSort';

describe('sortMastersByLoadOrder', () => {
  it('orders masters by load order (regression: masters could only be reordered by hand)', () => {
    expect(sortMastersByLoadOrder(['B.esp', 'Fallout4.esm', 'A.esm'], ['Fallout4.esm', 'A.esm', 'B.esp']))
      .toEqual(['Fallout4.esm', 'A.esm', 'B.esp']);
  });

  it('matches names case-insensitively and keeps unknown masters last in original order', () => {
    expect(sortMastersByLoadOrder(['Z.esm', 'fallout4.ESM', 'Y.esm'], ['Fallout4.esm']))
      .toEqual(['fallout4.ESM', 'Z.esm', 'Y.esm']);
  });
});

describe('loadOrderNames', () => {
  it('sorts GetActivePlugins rows by LoadOrder', () => {
    expect(loadOrderNames(JSON.stringify([{ Name: 'B', LoadOrder: 1 }, { Name: 'A', LoadOrder: 0 }]))).toEqual(['A', 'B']);
  });

  it('accepts a plain name list in its given order', () => {
    expect(loadOrderNames(JSON.stringify(['A', 'B']))).toEqual(['A', 'B']);
  });
});
