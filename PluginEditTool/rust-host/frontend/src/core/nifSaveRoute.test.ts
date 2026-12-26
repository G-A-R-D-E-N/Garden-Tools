import { expect, it } from 'vitest';
import { resolveCompatCall } from './rpcCompatRoutes';

const nif = (method: string, args: unknown[]) => resolveCompatCall('nif', method, args);

it('spells out an in-place NIF save for the host', () => {
  expect(nif('ApplyEdits', ['a.nif', '[]', '', 'sha']))
    .toMatchObject({ args: ['a.nif', '[]', 'a.nif', 'sha', true] });
  expect(nif('ApplyConnectPoints', ['a.nif', '[]', 'a.nif', false, 'sha']))
    .toMatchObject({ args: ['a.nif', '[]', 'a.nif', true, 'sha'] });
  expect(nif('SkinToolOp', ['a.nif', '', 'brush', '{}', false, 'sha']))
    .toMatchObject({ args: ['a.nif', 'a.nif', 'brush', '{}', true, 'sha'] });
  expect(nif('ClothApply', ['a.nif', '', 0, '{}', false, 'sha']))
    .toMatchObject({ args: ['a.nif', 'a.nif', 0, '{}', true, 'sha'] });
  expect(nif('ClothAttach', ['a.nif', 'd.nif', '', false, 'sha']))
    .toMatchObject({ args: ['a.nif', 'd.nif', 'a.nif', true, 'sha'] });
  expect(nif('ClothGenerate', ['a.nif', 'd.nif', 'm.nif', '{}', '', false, 'sha']))
    .toMatchObject({ args: ['a.nif', 'd.nif', 'm.nif', '{}', 'a.nif', true, 'sha'] });
});

it('saves a UV transform with no output in place', () => {
  expect(nif('UvTransform', ['a.nif', 3, 2, 0, 0, 1, 1, 0, '']))
    .toMatchObject({ args: ['a.nif', 3, 2, 0, 0, 1, 1, 0, 'a.nif', true] });
});

it('leaves a save to another file alone', () => {
  expect(nif('ApplyEdits', ['a.nif', '[]', 'b.nif', 'sha']))
    .toMatchObject({ args: ['a.nif', '[]', 'b.nif', 'sha'] });
});
