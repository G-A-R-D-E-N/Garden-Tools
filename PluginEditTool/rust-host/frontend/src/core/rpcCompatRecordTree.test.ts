import { describe, expect, it } from 'vitest';
import { normalizeRpcResult, resolveCompatCall } from './rpcCompat';

const versions = JSON.stringify([
  { plugin: 'Base.esm', signature: 'WEAP', fields: [{ path: 'FULL', value: 'Pipe', editable: false, ref: false }] },
  { plugin: 'Mod.esp', signature: 'WEAP', fields: [{ path: 'FULL', value: 'Pipe II', editable: true, ref: false }] },
]);
const tree = (plugin: string) =>
  normalizeRpcResult('backend', 'GetConflictMatrix', versions, 'backend', 'GetRecordTree', [plugin, '000801:Base.esm']);

describe('backend.GetRecordTree', () => {
  it('reads the conflict matrix of the record', () => {
    expect(resolveCompatCall('backend', 'GetRecordTree', ['Mod.esp', '000801:Base.esm']))
      .toEqual({ kind: 'call', target: 'backend', method: 'GetConflictMatrix', args: ['000801:Base.esm'] });
    expect(resolveCompatCall('backend', 'GetRecordTree', ['Mod.esp', ''])).toEqual({ kind: 'local', value: '[]' });
  });

  it('returns only the named plugin column', () => {
    expect(JSON.parse(tree('mod.esp') as string)).toMatchObject([{ key: 'FULL', value: 'Pipe II', editKind: 'Text' }]);
  });

  it('refuses a plugin with no version of the record', () => {
    expect(() => tree('Other.esp')).toThrow('Record does not have a version in Other.esp');
  });
});
