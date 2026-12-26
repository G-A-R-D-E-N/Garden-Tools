import { expect, it, vi } from 'vitest';
import type { Backend } from '../../core/backend';
import type { MastersHost } from '../../core/hosts/masters';
import { exportPluginRecords, exportSelectedRecords } from './recordExport';

const tree = (plugin: string, formKey: string) => JSON.stringify([
  { key: 'EDID', label: 'EDID', value: `${formKey}@${plugin}` },
  { key: 'WEAP\\Value', label: 'Value', value: '7' },
]);

const backendWith = (rows: number) => {
  const GetPluginWorklist = vi.fn(async (_plugin: string, _filter?: string, _type?: string, limit = 200, offset = 0) =>
    JSON.stringify({
      Total: rows, Counts: { Added: rows, Overrides: 0 },
      Rows: Array.from({ length: Math.max(0, Math.min(limit, rows - offset)) }, (_, i) => ({
        FormKey: `${(offset + i).toString(16).padStart(6, '0')}:Mod.esp`, EditorID: `R${offset + i}`, Type: 'WEAP', Kind: 'Added',
      })),
    }));
  const GetRecordTree = vi.fn(async (plugin: string, formKey: string) => tree(plugin, formKey));
  return { backend: { GetPluginWorklist, GetRecordTree } as unknown as Backend, GetPluginWorklist, GetRecordTree };
};

const masters = { List: vi.fn(async () => JSON.stringify({ masters: [{ index: 0, name: 'Fallout4.esm', size: 1, used: true }] })) } as unknown as MastersHost;

it('exports every record of a plugin across worklist pages with masters, counts and fields', async () => {
  const { backend, GetPluginWorklist, GetRecordTree } = backendWith(5001);
  const progress = vi.fn();
  const doc = await exportPluginRecords(backend, masters, 'Mod.esp', progress);

  expect(GetPluginWorklist.mock.calls.map(c => c[4])).toEqual([0, 5000]);
  expect(doc).toMatchObject({ kind: 'FO4IDE-RECORDS', version: 1, mode: 'plugin', plugin: 'Mod.esp', masters: ['Fallout4.esm'], counts: { Added: 5001 } });
  expect(doc.records).toHaveLength(5001);
  expect(GetRecordTree).toHaveBeenCalledTimes(5001);
  expect(doc.records[5000]).toEqual({
    plugin: 'Mod.esp', formKey: '001388:Mod.esp', editorId: 'R5000', type: 'WEAP', kind: 'Added',
    fields: [{ key: 'EDID', label: 'EDID', value: '001388:Mod.esp@Mod.esp' }, { key: 'WEAP\\Value', label: 'Value', value: '7' }],
  });
  expect(progress).toHaveBeenLastCalledWith(5001, 5001);
});

it('refuses a plugin export whose record list ends before its total', async () => {
  const { backend, GetPluginWorklist } = backendWith(3);
  GetPluginWorklist.mockResolvedValueOnce(JSON.stringify({ Total: 3, Rows: [] }));
  await expect(exportPluginRecords(backend, undefined, 'Mod.esp')).rejects.toThrow('ended early');
});

it('exports only the selected record versions, each from its own plugin', async () => {
  const { backend, GetPluginWorklist, GetRecordTree } = backendWith(10);
  const doc = await exportSelectedRecords(backend, [
    { plugin: 'A.esp', formKey: '000800:Fallout4.esm', type: 'WEAP' },
    { plugin: 'B.esp', formKey: '000800:Fallout4.esm', editorId: 'Kept', type: 'WEAP' },
  ]);

  expect(GetPluginWorklist).not.toHaveBeenCalled();
  expect(GetRecordTree.mock.calls).toEqual([['A.esp', '000800:Fallout4.esm'], ['B.esp', '000800:Fallout4.esm']]);
  expect(doc.mode).toBe('selection');
  expect(doc.records.map(r => [r.plugin, r.editorId])).toEqual([['A.esp', '000800:Fallout4.esm@A.esp'], ['B.esp', 'Kept']]);
});

it('fails a plugin export when the masters list reports an error', async () => {
  const { backend } = backendWith(2);
  const broken = { List: vi.fn(async () => JSON.stringify({ error: 'Plugin not loaded' })) } as unknown as MastersHost;
  await expect(exportPluginRecords(backend, broken, 'Mod.esp')).rejects.toThrow('Plugin not loaded');
});

it('fails an export when a record tree reply is not a field list', async () => {
  const { backend, GetRecordTree } = backendWith(2);
  GetRecordTree.mockResolvedValueOnce(JSON.stringify({ error: 'bad' }));
  await expect(exportSelectedRecords(backend, [{ plugin: 'A.esp', formKey: '000800:A.esp' }])).rejects.toThrow('unexpected reply');
});

it('stops and rejects when a record read fails part way through, without reporting completion', async () => {
  const { backend, GetRecordTree } = backendWith(3);
  GetRecordTree.mockImplementationOnce(async (p: string, f: string) => tree(p, f)).mockRejectedValueOnce(new Error('pipe closed'));
  const progress = vi.fn();
  await expect(exportPluginRecords(backend, masters, 'Mod.esp', progress)).rejects.toThrow('pipe closed');
  expect(GetRecordTree).toHaveBeenCalledTimes(2);
  expect(progress.mock.calls).toEqual([[1, 3]]);
});

it('fails a plugin export when no masters host is available', async () => {
  const { backend, GetRecordTree } = backendWith(2);
  await expect(exportPluginRecords(backend, undefined, 'Mod.esp')).rejects.toThrow('masters list is not available');
  expect(GetRecordTree).not.toHaveBeenCalled();
});
