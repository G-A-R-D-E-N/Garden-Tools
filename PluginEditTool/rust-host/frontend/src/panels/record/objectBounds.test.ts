import { afterEach, expect, it, vi } from 'vitest';
import type { ConflictFieldRow, ConflictMatrix } from '../../core/backend';
import { isModelPathField, objectBoundsPreview, objectBoundsSummary, recalculateObjectBounds, recordModelPath, refreshBoundsAfterModelEdit, type ObjectBoundsReport } from './objectBounds';

const report = (over: Partial<ObjectBoundsReport> = {}): ObjectBoundsReport => ({
  plugin: 'Patch.esp', applied: false, changedCount: 1, unchanged: 2, skippedCount: 1,
  changed: [{ formKey: '000901:Patch.esp', editorId: 'Crate', signature: 'STAT', model: 'Test\\Crate.nif', before: null, after: [-2, -3, 0, 2, 3, 5] }],
  skipped: [{ formKey: '000902:Patch.esp', reason: 'The model was not found in the loose files or archives' }],
  truncated: false, ...over,
});

const install = (fn: (plugin: string, keys: string, apply: boolean) => Promise<string>) => {
  const RecalculateObjectBounds = vi.fn(fn);
  window.chrome = { webview: { hostObjects: { nif: { RecalculateObjectBounds } as never }, addEventListener: vi.fn(), removeEventListener: vi.fn() } };
  return RecalculateObjectBounds;
};

afterEach(() => { delete window.chrome; });

it('describes a preview with the old and new bounds of each record', () => {
  const text = objectBoundsPreview(report());
  expect(text).toContain('1 record(s) in Patch.esp have bounds that differ from their model.');
  expect(text).toContain('STAT Crate: none becomes (-2, -3, 0) to (2, 3, 5)');
  expect(text).toContain('1 skipped, for example 000902:Patch.esp: The model was not found');
  expect(text).toContain('Write the new bounds into Patch.esp?');
});

it('says when nothing needs changing', () => {
  expect(objectBoundsSummary(report({ changedCount: 0, changed: [], skippedCount: 0, skipped: [] })))
    .toBe('Every measured record in Patch.esp already has bounds that match its model. 2 already match.');
});

it('previews, asks, then writes the bounds for one record', async () => {
  const host = install(async (_p, _k, apply) => JSON.stringify(report(apply ? { applied: true, written: 1 } : {})));
  const confirm = vi.fn(async () => true);
  const setStatus = vi.fn();
  await expect(recalculateObjectBounds({ plugin: 'Patch.esp', formKeys: ['000901:Patch.esp'], confirm, setStatus })).resolves.toBe(true);
  expect(host.mock.calls).toEqual([
    ['Patch.esp', '["000901:Patch.esp"]', false],
    ['Patch.esp', '["000901:Patch.esp"]', true],
  ]);
  expect(confirm).toHaveBeenCalledOnce();
  expect(setStatus).toHaveBeenLastCalledWith(expect.stringContaining('Wrote bounds on 1 record(s) in Patch.esp.'));
});

it('writes nothing when the preview is declined or already matches', async () => {
  const host = install(async () => JSON.stringify(report()));
  const setStatus = vi.fn();
  await expect(recalculateObjectBounds({ plugin: 'Patch.esp', formKeys: null, confirm: async () => false, setStatus })).resolves.toBe(false);
  expect(host).toHaveBeenCalledOnce();
  expect(host).toHaveBeenCalledWith('Patch.esp', '', false);
  expect(setStatus).toHaveBeenLastCalledWith('Bounds left as they were.');

  host.mockImplementation(async () => JSON.stringify(report({ changedCount: 0, changed: [] })));
  const confirm = vi.fn(async () => true);
  await expect(recalculateObjectBounds({ plugin: 'Patch.esp', formKeys: null, confirm, setStatus })).resolves.toBe(false);
  expect(confirm).not.toHaveBeenCalled();
});

it('explains that the browser build cannot measure models', async () => {
  const setStatus = vi.fn();
  await expect(recalculateObjectBounds({ plugin: 'Patch.esp', formKeys: null, confirm: async () => true, setStatus })).resolves.toBe(false);
  expect(setStatus).toHaveBeenCalledWith('Recalculating bounds needs the desktop app.');
});

// Regression: matching subrecord signatures, which the host never sends, leaves every record without a preview or new bounds.
it('knows which schema paths hold a model path', () => {
  for (const path of ['STAT\\Model', 'WEAP\\Model', 'ARMO\\MaleWorldModel', 'ARMO\\FemaleWorldModel', 'DEBR\\Model[0]']) {
    expect(isModelPathField(path), path).toBe(true);
  }
  for (const path of ['STAT\\ModelInfoTextureFileHash', 'ACTI\\DestructionStageModel', 'WEAP\\FirstPersonModel', 'STAT\\Model\\Count', 'FULL']) {
    expect(isModelPathField(path), path).toBe(false);
  }
});

it('writes bounds straight away after a model edit and reports the result', async () => {
  const host = install(async () => JSON.stringify(report({ applied: true, written: 1 })));
  await expect(refreshBoundsAfterModelEdit('Patch.esp', '000901:Patch.esp')).resolves.toBe('Object bounds now match the new model: (-2, -3, 0) to (2, 3, 5).');
  expect(host).toHaveBeenCalledWith('Patch.esp', '["000901:Patch.esp"]', true);

  host.mockImplementation(async () => JSON.stringify(report({ changedCount: 0, changed: [], skippedCount: 1 })));
  await expect(refreshBoundsAfterModelEdit('Patch.esp', '000902:Patch.esp')).resolves.toBe('Object bounds were not updated: The model was not found in the loose files or archives.');

  host.mockImplementation(async () => JSON.stringify(report({ changedCount: 0, changed: [], skipped: [{ formKey: '000904:Patch.esp', reason: 'GLOB records have no object bounds' }] })));
  await expect(refreshBoundsAfterModelEdit('Patch.esp', '000904:Patch.esp')).resolves.toBeNull();
});

const field = (Field: string, Values: string[]): ConflictFieldRow => ({
  Field, DisplayLabel: Field, Level: 1, Values, Differs: false, Statuses: [], Severity: '', Kind: 'Value',
  Group: '', GroupLabel: '', IsSummary: false, HasChildren: false, EditKind: 'Text', EnumOptions: null, RefType: null, RefTypes: null,
});
const modelMatrix = (Type: string, Rows: ConflictFieldRow[]): ConflictMatrix => ({
  FormKey: '000900:Base.esm', EditorID: 'Thing', Type, Winner: 'Patch.esp', Plugins: ['Base.esm', 'Patch.esp'], Rows, Level: '',
});

it('recordModelPath reads the model of the given column, the male then female world model for armor', () => {
  const stat = modelMatrix('STAT', [field('FULL', ['Crate', 'Crate']), field('STAT\\Model', ['Old\\Crate.nif', ' New\\Crate.nif '])]);
  expect(recordModelPath(stat, 1)).toBe('New\\Crate.nif');
  expect(recordModelPath(stat, 0)).toBe('Old\\Crate.nif');
  expect(recordModelPath(stat, -1)).toBe('');

  const male = 'ARMO\\MaleWorldModel';
  const female = 'ARMO\\FemaleWorldModel';
  expect(recordModelPath(modelMatrix('ARMO', [field(male, ['', '']), field(female, ['F.nif', 'F2.nif'])]), 1)).toBe('F2.nif');
  expect(recordModelPath(modelMatrix('ARMO', [field(female, ['F.nif', 'F.nif']), field(male, ['M.nif', 'M.nif'])]), 1)).toBe('M.nif');
  expect(recordModelPath(modelMatrix('ARMO', [field('ARMO\\Model', ['X.nif', 'X.nif'])]), 1)).toBe('');

  expect(recordModelPath(modelMatrix('WEAP', [field('WEAP\\FirstPersonModel', ['1st.nif', '1st.nif'])]), 1)).toBe('');
  expect(recordModelPath(modelMatrix('DEBR', [field('DEBR\\Model[0]', ['D.nif', 'D.nif'])]), 1)).toBe('D.nif');
  expect(recordModelPath(modelMatrix('GLOB', [field('GLOB\\Value', ['1', '1'])]), 1)).toBe('');
  expect(recordModelPath(modelMatrix('STAT', [field('STAT\\ModelInfoAddonNode', ['abc', 'abc']), field('STAT\\Model', ['', ''])]), 1)).toBe('');
});
