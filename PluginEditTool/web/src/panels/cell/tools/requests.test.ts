import { describe, expect, it } from 'vitest';
import { hexToColor, parsePositive, parseSize, parseTransform, transformAt } from './authoredRequest';
import { buildRequest, buildTargets, emptyBatchForm, previewText } from './batchRequest';
import { addToBasket, buildCollectionRequest, emptyCollectionForm, planText } from './collectionRequest';

describe('authoredRequest', () => {
  describe('authored request helpers', () => {
    it('converts rotation from degrees to radians and rejects text', () => {
      const form = { ...transformAt({ x: 1, y: 2, z: 3 }), rz: '90' };
      const parsed = parseTransform(form);
      expect(parsed).toHaveProperty('value');
      if ('value' in parsed) {
        expect(parsed.value).toMatchObject({ x: 1, y: 2, z: 3, rx: 0, ry: 0 });
        expect(parsed.value.rz).toBeCloseTo(Math.PI / 2, 6);
      }
      expect(parseTransform({ ...form, x: 'abc' })).toHaveProperty('error');
      expect(parseTransform({ ...form, y: '' })).toHaveProperty('error');
    });

    it('checks sizes with and without zero allowed', () => {
      expect(parseSize(['1', '2', '3'], false)).toEqual({ value: { x: 1, y: 2, z: 3 } });
      expect(parseSize(['0', '2', '3'], false)).toHaveProperty('error');
      expect(parseSize(['0', '2', '3'], true)).toEqual({ value: { x: 0, y: 2, z: 3 } });
      expect(parseSize(['-1', '2', '3'], true)).toHaveProperty('error');
      expect(parsePositive('5', 'Width')).toEqual({ value: 5 });
      expect(parsePositive('0', 'Width')).toEqual({ error: 'Width must be a positive number.' });
    });

    it('turns a hex colour into four floats', () => {
      expect(hexToColor('#ff0000')).toEqual([1, 0, 0, 1]);
      expect(hexToColor('nonsense')).toEqual([1, 1, 1, 1]);
    });
  });
});

describe('batchRequest', () => {
  const ctx = { selectedKey: '000811:Base.esm', cellKey: '000802:Base.esm' };

  describe('batch request', () => {
    it('targets the selected reference only for the references scope', () => {
      const form = { ...emptyBatchForm('000820:Base.esm'), scope: 'references' as const };
      expect(buildTargets(form, ctx)).toEqual({ value: { scope: 'references', references: ['000811:Base.esm'] } });
      expect(buildTargets(form, { ...ctx, selectedKey: null })).toHaveProperty('error');
    });

    it('keeps the base filter optional for a cell and required for all loaded cells', () => {
      expect(buildTargets(emptyBatchForm(), ctx)).toEqual({ value: { scope: 'cell', cell: '000802:Base.esm' } });
      expect(buildTargets({ ...emptyBatchForm('000820:Base.esm') }, ctx)).toEqual({
        value: { scope: 'cell', cell: '000802:Base.esm', matchBase: '000820:Base.esm' } });
      expect(buildTargets({ ...emptyBatchForm(), scope: 'loaded' }, ctx)).toHaveProperty('error');
      expect(buildTargets({ ...emptyBatchForm('000820:Base.esm'), scope: 'loaded' }, ctx))
        .toEqual({ value: { scope: 'loaded', matchBase: '000820:Base.esm' } });
    });

    it('refuses an empty action and builds each change kind', () => {
      expect(buildRequest(emptyBatchForm(), ctx)).toHaveProperty('error');
      const form = {
        ...emptyBatchForm(), replaceBase: '000911:Bases.esm', parentChange: 'set' as const, parent: '000812:Base.esm',
        parentFlags: 1, layerChange: 'clear' as const, persistence: 'temporary' as const,
      };
      expect(buildRequest(form, ctx)).toEqual({ value: {
        scope: 'cell', cell: '000802:Base.esm',
        action: { replaceBase: '000911:Bases.esm', enableParent: { parent: '000812:Base.esm', flags: 1 },
          layer: null, persistent: false },
      } });
    });

    it('refuses a set change with no value', () => {
      expect(buildRequest({ ...emptyBatchForm(), parentChange: 'set' }, ctx)).toHaveProperty('error');
      expect(buildRequest({ ...emptyBatchForm(), layerChange: 'set' }, ctx)).toHaveProperty('error');
    });

    it('words the preview', () => {
      expect(previewText(0, 0, 2000, false)).toMatch(/No placed/);
      expect(previewText(1, 1, 2000, false)).toBe('1 reference in 1 cell will change.');
      expect(previewText(12, 3, 2000, false)).toBe('12 references in 3 cells will change.');
      expect(previewText(2001, 9, 2000, true)).toMatch(/More than 2000/);
    });
  });
});

describe('collectionRequest', () => {
  const ctx = { cellKey: '000802:Base.esm', selectedPosition: { x: 1, y: 2, z: 3 } };

  describe('collection request', () => {
    it('needs members, either listed or gathered by base', () => {
      expect(buildCollectionRequest(emptyCollectionForm(), ctx, false)).toHaveProperty('error');
      const form = { ...emptyCollectionForm(), basket: ['000811:Base.esm'] };
      expect(buildCollectionRequest(form, ctx, false)).toEqual({ value: { kind: 'scol', references: ['000811:Base.esm'] } });
      expect(buildCollectionRequest({ ...emptyCollectionForm(), gatherBase: '000911:S.esm' }, ctx, false)).toEqual({
        value: { kind: 'scol', references: [], cell: '000802:Base.esm', matchBase: '000911:S.esm' } });
      expect(buildCollectionRequest({ ...emptyCollectionForm(), gatherBase: '000911:S.esm' }, { ...ctx, cellKey: undefined }, false))
        .toHaveProperty('error');
    });

    it('checks the editor id and carries the replace option and pivot on create', () => {
      const form = { ...emptyCollectionForm(), basket: ['000811:Base.esm'], kind: 'pkin' as const, pivotAtSelected: true };
      expect(buildCollectionRequest(form, ctx, true)).toHaveProperty('error');
      expect(buildCollectionRequest({ ...form, editorId: 'bad id' }, ctx, true)).toHaveProperty('error');
      expect(buildCollectionRequest({ ...form, editorId: 'MyPack', replaceMembers: true }, ctx, true)).toEqual({
        value: { kind: 'pkin', references: ['000811:Base.esm'], pivot: { x: 1, y: 2, z: 3 }, editorId: 'MyPack', replaceMembers: true } });
      expect(buildCollectionRequest({ ...form, editorId: 'MyPack' }, { ...ctx, selectedPosition: null }, true)).toHaveProperty('error');
    });

    it('keeps the basket free of duplicates and words the plan', () => {
      expect(addToBasket(['a'], 'a')).toEqual(['a']);
      expect(addToBasket(['a'], 'b')).toEqual(['a', 'b']);
      const members = [{ reference: 'a', base: 'b', baseType: 'STAT' }];
      expect(planText({ cell: 'c', pivot: { x: 0, y: 0, z: 0 }, members, refused: [], skipped: [] }, 'scol')).toBe('1 reference will make one static collection.');
      expect(planText({ cell: 'c', pivot: { x: 0, y: 0, z: 0 }, members, refused: ['a: bad', 'b: bad'], skipped: [] }, 'pkin')).toBe('Refused: a: bad (+1 more)');
    });
  });
});
