import { describe, expect, it } from 'vitest';
import { snapshotOf } from '../Editors/record/recordModel';
import type { ConflictMatrix } from './hosts/conflicts';
import { normalizeRpcResult, resolveCompatCall } from './rpcCompat';
import { adaptConflictMatrix, adaptRecordsGrid, mergeWorkspacePlugins } from './rpcCompatRecords';

const cell = (path: string, value: string, ref = false) => ({ path, value, ref, editable: !path.endsWith('\\Count') });
const version = (plugin: string, fields: unknown[]) => ({ plugin, signature: 'OMOD', editorId: 'Mod', fields });
const adapt = (versions: unknown[]) =>
  JSON.parse(adaptConflictMatrix(JSON.stringify(versions), '000800:A.esm')!) as ConflictMatrix;

const matrix = adapt([
  version('A.esm', [
    cell('OMOD\\Weight', '1'),
    cell('OMOD\\Keywords[0]', '000001:A.esm', true),
    cell('OMOD\\Keywords\\Count', '1'),
  ]),
  version('B.esp', [
    cell('OMOD\\Weight', '2'),
    cell('OMOD\\Keywords[0]', '000001:A.esm', true),
    cell('OMOD\\Keywords[1]', '000002:A.esm', true),
    cell('OMOD\\Keywords\\Count', '2'),
  ]),
]);
const row = (field: string) => matrix.Rows.find(r => r.Field === field)!;

describe('adaptConflictMatrix', () => {
  it('turns each plugin version into a column of field rows', () => {
    expect(matrix.Plugins).toEqual(['A.esm', 'B.esp']);
    expect(matrix.FieldsUnavailable).toBeUndefined();
    expect(matrix.Level).toBe('conflict');
    expect(matrix.Rows.map(r => r.Field)).toEqual([
      'OMOD\\Weight', 'OMOD\\Keywords[0]', 'OMOD\\Keywords[1]', 'OMOD\\Keywords\\Count',
    ]);
    expect(row('OMOD\\Weight')).toMatchObject({ Values: ['1', '2'], Statuses: ['master', 'win'], Differs: true });
    expect(row('OMOD\\Keywords[0]')).toMatchObject({ Statuses: ['master', 'identical'], Differs: false, EditKind: 'Ref' });
    expect(row('OMOD\\Keywords[1]')).toMatchObject({ Values: ['', '000002:A.esm'], Editable: [false, true] });
  });

  it('gives a version no entry for an element it does not carry', () => {
    const paths = (plugin: string) => snapshotOf(matrix, plugin)!.fields.map(f => f.path);
    expect(paths('A.esm')).toEqual(['OMOD\\Weight', 'OMOD\\Keywords[0]']);
    expect(paths('B.esp')).toEqual(['OMOD\\Weight', 'OMOD\\Keywords[0]', 'OMOD\\Keywords[1]']);
    expect(snapshotOf(matrix, 'B.esp')!.counts.get('Keywords')).toBe(2);
  });

  it('flags fields as unavailable when the host sends none', () => {
    expect(adapt([{ plugin: 'A.esm', signature: 'OMOD' }])).toMatchObject({ Rows: [], FieldsUnavailable: true });
  });
});

describe('element and cleaning calls on the Rust host', () => {
  it('sends element calls to the workspace target with their argument order', () => {
    const methods = ['DescribeElement', 'AddElement', 'AddLinkedElement', 'RemoveElement', 'MoveElement', 'ClearElement', 'ResetElement',
      'ChangeElementMember', 'CopyElementToSelected', 'RemoveElementFromSelected',
      'SetFurnitureMarkers', 'CleanPlugin', 'CleanPluginsBatch',
      'RemoveIdenticalToMaster'];
    const args = ['A.esp', '000800:A.esp', 'Items[0]', -1];
    for (const method of methods) {
      expect(resolveCompatCall('plugin', method, args)).toEqual({ kind: 'call', target: 'workspace', method, args });
    }
  });

  it('answers a linked element add with text, as its callers expect', () => {
    expect(normalizeRpcResult('workspace', 'AddLinkedElement', { ok: true, plugin: 'A.esp' })).toBe('Saved.');
  });
});

describe('adaptRecordsGrid', () => {
  it('turns host link fields into columns the Story Manager can read', () => {
    const rows = [{ formKey: '000801:A.esp', links: { 'SMQN\\ParentNode': '000800:A.esp', 'SMQN\\PreviousNode': '' } }];
    const grid = JSON.parse(adaptRecordsGrid(JSON.stringify({ total: 1, rows })) as string);
    expect(grid.columns.slice(-2)).toEqual(['SMQN\\ParentNode', 'SMQN\\PreviousNode']);
    expect(grid.rows[0].cells.slice(-2)).toEqual(['000800:A.esp', '']);
  });
});

describe('record dependencies', () => {
  it('routes GetDependencies to diagnostics and replies with JSON text', () => {
    expect(resolveCompatCall('backend', 'GetDependencies', ['000800:A.esp'])).toEqual({
      kind: 'call', target: 'diagnostics', method: 'GetRecordDependencies', args: ['000800:A.esp'],
    });
    expect(normalizeRpcResult('diagnostics', 'GetRecordDependencies', [{ Plugin: 'A.esp' }], 'backend', 'GetDependencies'))
      .toBe('[{"Plugin":"A.esp"}]');
  });
});

describe('mergeWorkspacePlugins', () => {
  it('marks pending edits, adds header kinds and lists open plugins outside the load order', () => {
    const merged = mergeWorkspacePlugins('["Base.esp"]', {
      plugins: [{ name: 'base.esp', dirty: true }, { name: 'New.esp', dirty: false }],
      loaded: [{ Name: 'Base.esp', Kind: 'light', Localized: true }],
    });
    expect(merged).toEqual([
      { Name: 'Base.esp', Kind: 'light', Localized: true, Pending: true },
      { Name: 'New.esp', Pending: false },
    ]);
  });
});

describe('record field projection', () => {
  const unset = (path: string) => ({ path, value: '', editable: true, available: false });
  const set = (path: string, value: string) => ({ path, value, editable: true, available: true });
  const misc = (plugin: string, fields: unknown[], raw: unknown[] = []) => ({ plugin, signature: 'MISC', fields, raw });
  const sub = (signature: string, digest: string) => ({ signature, value: `${signature} bytes`, digest });

  // Regression: an unset optional field vanishing, or reading as a conflict when no version sets it.
  it('keeps unset fields as editable rows and compares only the set ones', () => {
    const rows = adapt([
      misc('A.esm', [unset('MISC\\Full'), unset('MISC\\PickUpSound')]),
      misc('B.esp', [unset('MISC\\Full'), set('MISC\\PickUpSound', '000802:A.esm')]),
    ]).Rows;
    expect(rows[0]).toMatchObject({ Field: 'MISC\\Full', Values: ['', ''], Editable: [true, true], Differs: false });
    expect(rows[1]).toMatchObject({ Differs: true, Statuses: ['notdefined', 'only'] });
  });

  // Regression: an empty Raw view, or a subrecord-only change hidden from the conflict level.
  it('adds a raw row per subrecord occurrence under a count row', () => {
    const result = adapt([
      misc('A.esm', [], [sub('KWDA', '1')]),
      misc('B.esp', [], [sub('KWDA', '1'), sub('KWDA', '2')]),
    ]);
    expect(result.Rows.map(r => [r.Field, r.Values, r.Differs])).toEqual([
      ['Subrecords', ['1', '2'], true],
      ['Subrecords\\KWDA[0]', ['KWDA bytes', 'KWDA bytes'], false],
      ['Subrecords\\KWDA[1]', ['', 'KWDA bytes'], true],
    ]);
    expect(result.Rows.every(r => r.Group === 'Raw' && r.Editable?.every(e => !e))).toBe(true);
    expect(result.Level).toBe('conflict');
  });

  // Regression: the spreadsheet losing its field columns, or offering a cell the record does not have.
  it('gives the grid a column per field path with each record own editability', () => {
    const fields = (...cells: unknown[]) => [{ path: 'EDID', value: 'Mod', editable: true }, ...cells];
    const grid = JSON.parse(adaptRecordsGrid(JSON.stringify({ total: 2, rows: [
      { formKey: '000800:A.esp', editorId: 'Mod', fields: fields(set('MISC\\Keywords[0]', 'k')) },
      { formKey: '000801:A.esp', editorId: 'Mod', fields: fields(unset('MISC\\Full')) },
    ] })) as string);
    expect(grid.columns).toEqual(['FormKey', 'EDID', 'MISC\\Full', 'MISC\\Keywords[0]']);
    expect(grid.rows[0].editable).toEqual([false, true, false, true]);
    expect(grid.rows[1].editable).toEqual([false, true, true, false]);
  });

  // Regression: an Editor ID edit sent to SetRecordField, which rejects EDID as an unknown path.
  it('routes an Editor ID edit to its own operation and replies with a message', () => {
    expect(resolveCompatCall('backend', 'SetField', ['A.esp', '000800:A.esp', 'EDID', 'New'])).toEqual({
      kind: 'call', target: 'workspace', method: 'SetRecordEditorId', args: ['A.esp', '000800:A.esp', 'New'],
    });
    expect(normalizeRpcResult('workspace', 'SetRecordEditorId', {}, 'backend', 'SetField')).toBe('Saved.');
  });
});
