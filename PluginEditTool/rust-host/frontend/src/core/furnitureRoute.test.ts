import { expect, it } from 'vitest';
import { resolveCompatCall } from './rpcCompatRoutes';

it('sends furniture marker writes to the workspace host', () => {
  expect(resolveCompatCall('backend', 'SetFurnitureMarkers', ['a.esp', '000800:a.esp', '[]']))
    .toEqual({ kind: 'call', target: 'workspace', method: 'SetFurnitureMarkers', args: ['a.esp', '000800:a.esp', '[]'] });
});
