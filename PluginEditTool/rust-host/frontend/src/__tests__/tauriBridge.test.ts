import { describe, expect, it } from 'vitest';
import { normalizeRpcResult, resolveCompatCall } from '../core/rpcCompat';

describe('rpcCompat host bridge mapping', () => {
  it('remaps classic calls onto current Rust host targets', () => {
    expect(resolveCompatCall('cell', 'ListCells', [{ query: 'Vault', kind: 'interior', limit: 10 }])).toEqual({
      kind: 'call', target: 'cell', method: 'ListCells', args: ['interior', 'Vault', 10],
    });
    expect(resolveCompatCall('backend', 'SearchRecords', ['laser', 'WEAP', '', '', '', '', '', '', 50])).toEqual({
      kind: 'call', target: 'records', method: 'SearchRecords', args: ['laser', 'WEAP', 50],
    });
    expect(resolveCompatCall('backend', 'SearchRecords', ['^kw', '', true])).toEqual({
      kind: 'call', target: 'records', method: 'SearchRecordsFiltered', args: ['^kw', '', true],
    });
    expect(resolveCompatCall('backend', 'GetHistory', ['000800:A.esp'])).toEqual({
      kind: 'call', target: 'diagnostics', method: 'GetRecordHistory', args: ['000800:A.esp'],
    });
    expect(normalizeRpcResult('diagnostics', 'GetRecordHistory', [])).toBe('[]');
    const filtered = ['las.r', 'WEAP', true];
    expect(resolveCompatCall('backend', 'SearchRecords', filtered)).toEqual({
      kind: 'call', target: 'records', method: 'SearchRecordsFiltered', args: filtered,
    });
    expect(resolveCompatCall('backend', 'CheckForErrors', ['A.esp', 500, '000800:A.esp', ''])).toEqual({
      kind: 'call', target: 'diagnostics', method: 'CheckForErrors', args: ['A.esp', 500, '000800:A.esp', ''],
    });
    expect(resolveCompatCall('settings', 'OpenCodeAuthStatus', [])).toMatchObject({ kind: 'call' });
    expect(resolveCompatCall('updater', 'CheckForUpdates', [])).toMatchObject({ kind: 'call' });
    expect(resolveCompatCall('debugTools', 'Run', [])).toMatchObject({ kind: 'call' });
    expect(resolveCompatCall('assistant', 'Ask', ['{}'])).toEqual({
      kind: 'call', target: 'assistant', method: 'Ask', args: ['{}'],
    });
    expect(resolveCompatCall('assetPipeline', 'CollectPlugin', ['A.esp'])).toEqual({
      kind: 'call', target: 'assetPipeline', method: 'CollectPlugin', args: ['A.esp'],
    });
  });

  it('keeps the caller filter on archive and audio save dialogs', () => {
    const args = ['Save the new .ba2 as', 'Bethesda archive (*.ba2)|*.ba2|All files|*.*'];
    for (const target of ['archive', 'audio']) {
      expect(resolveCompatCall(target, 'BrowseForSave', args)).toEqual({
        kind: 'call', target: 'material', method: 'BrowseForSave', args,
      });
    }
  });

  it('normalizes Rust-shaped replies into the JSON strings and grid rows the classic UI reads', () => {
    const grid = normalizeRpcResult('backend', 'GetRecordsGrid', {
      total: 1, offset: 0,
      rows: [{ formKey: '000800:Mod.esp', signature: 'WEAP', editorId: 'Laser', name: 'Laser Gun', flags: 1, deleted: false }],
    });
    expect(JSON.parse(String(grid))).toEqual({
      columns: ['FormKey', 'Signature', 'Name', 'Flags', 'Deleted'],
      rows: [{
        formKey: '000800:Mod.esp', editorId: 'Laser',
        cells: ['000800:Mod.esp', 'WEAP', 'Laser Gun', '1', 'No'],
        editable: [false, false, false, false, false],
      }],
      total: 1, offset: 0,
    });
    const hits = normalizeRpcResult('records', 'SearchRecords', {
      hits: [{ formKey: '000800:Mod.esp', editorId: 'Laser', signature: 'WEAP', plugin: 'Mod.esp' }],
    });
    expect(JSON.parse(String(hits))).toEqual([
      { FormKey: '000800:Mod.esp', EditorID: 'Laser', Type: 'WEAP', Plugin: 'Mod.esp' },
    ]);
    expect(normalizeRpcResult('archive', 'List', { ok: true })).toBe('{"ok":true}');
  });
});
