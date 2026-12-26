import { expect, it } from 'vitest';
import { donorRows } from './collisionModel';

it('lists one donor choice per owner, in host order', () => {
  const owners = [{ ownerBlock: 3, bodyId: 0, targetNode: 'A' }, { ownerBlock: 5, bodyId: 1, targetNode: 'B' }];
  const rows = donorRows({ collisions: [{ block: 9, owners }, { block: 12, owners: [] }] });
  expect(rows.map(row => [row.block, row.owner, row.bodyId, row.node])).toEqual([[9, 3, 0, 'A'], [9, 5, 1, 'B']]);
});
