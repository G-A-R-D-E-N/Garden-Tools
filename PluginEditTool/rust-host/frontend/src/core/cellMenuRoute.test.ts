import { expect, it } from 'vitest';
import { resolveCompatCall } from './rpcCompatRoutes';

it('sends the cell menu writes to the cell target with their arguments', () => {
  for (const method of ['CreateInteriorCell', 'DuplicateInteriorCell', 'CreateWorldspace', 'DeleteCell']) {
    expect(resolveCompatCall('backend', method, ['Patch.esp', 'Name']))
      .toEqual({ kind: 'call', target: 'cell', method, args: ['Patch.esp', 'Name'] });
  }
});
