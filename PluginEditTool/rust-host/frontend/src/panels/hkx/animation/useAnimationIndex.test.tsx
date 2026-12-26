import { act, renderHook } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import { useHkxBody } from '../useHkxBody';
import { assetPathOf, bodyTextureRoot, rememberExtracted, useAnimationIndex, type IndexQuery } from './useAnimationIndex';

afterEach(() => { vi.restoreAllMocks(); vi.unstubAllGlobals(); });

it('keeps the extracted asset path in memory when storage is full', () => {
  vi.spyOn(Storage.prototype, 'setItem').mockImplementation(() => { throw new Error('QuotaExceededError'); });
  rememberExtracted({ path: 'C:/Temp/full.hkx', extracted: true, asset: 'meshes/a/walk.hkx' });
  expect(assetPathOf('C:/Temp/full.hkx')).toBe('meshes/a/walk.hkx');
});

it('reports a body NIF with no shapes as not opened, so the folder body can be offered', async () => {
  vi.stubGlobal('chrome', { webview: { hostObjects: { nif: { GeoSkinned: async () => '{"shapes":[]}' } } } });
  const { result } = renderHook(() => ({ body: useHkxBody(() => {}), index: useAnimationIndex(undefined, {} as IndexQuery) }));
  const loose = { label: 'Data', origin: 'loose' as const, source: '', file: 'C:/Data/body.nif' };
  let opened = true;
  await act(async () => {
    opened = await result.current.index.open(loose, 'body.nif', file => result.current.body.showBody(file, ''));
  });
  expect(opened).toBe(false);
});

it('takes a picked loose mesh texture root from its provider, not from its path', async () => {
  const { result } = renderHook(() => useAnimationIndex(undefined, {} as IndexQuery));
  const file = 'C:/mods/Wolf/Meshes/actors/Meshes/body.nif';
  const loose = { label: 'Wolf', origin: 'loose' as const, source: 'C:/mods/Wolf', file };
  await act(async () => { await result.current.open(loose, 'meshes/actors/meshes/body.nif', () => true); });
  expect(bodyTextureRoot(file, 'D:/Data')).toBe('C:/mods/Wolf');
});
