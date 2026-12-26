import { describe, expect, it, vi } from 'vitest';
import { startRun, type LogLine, type WorkerLike } from './applyScriptRunner';
import { EXAMPLE_SCRIPTS } from './applyScriptExamples';
import { createLoopbackWorker } from './loopbackWorker';

function tapMessages(worker: WorkerLike, messages: Array<{ t: string; n?: number }>): WorkerLike {
  let handler: WorkerLike['onmessage'] = null;
  Object.defineProperty(worker, 'onmessage', {
    configurable: true,
    get: () => handler,
    set: (next: WorkerLike['onmessage']) => {
      handler = next && ((event: { data: unknown }) => { messages.push(event.data as { t: string; n?: number }); next(event); });
    },
  });
  return worker;
}

const page = (columns: string[], rows: Array<[string, string, string[], boolean[]]>, total = rows.length) =>
  JSON.stringify({ columns, total, offset: 0, rows: rows.map(([formKey, editorId, cells, editable]) => ({ formKey, editorId, cells, editable })) });

function runScript(code: string, opts: { dryRun?: boolean; signature?: string; backend?: Record<string, (...a: unknown[]) => unknown>; createWorker?: (code: string) => WorkerLike } = {}) {
  const calls: Array<{ method: string; args: unknown[] }> = [];
  const backend = opts.backend ?? {};
  const logs: LogLine[] = [];
  const handle = startRun(
    { code, plugins: ['Mod.esp'], signature: opts.signature ?? 'WEAP', dryRun: opts.dryRun ?? false,
      maxWrites: 1000, timeoutMs: 30000, writable: () => true },
    {
      invoke: async (method, args) => { calls.push({ method, args }); return backend[method](...args); },
      createWorker: opts.createWorker ?? createLoopbackWorker,
      onLog: l => logs.push(l),
    });
  return { handle, calls, logs };
}

const grid = page(['EDID', 'WEAP\\Full'], [
  ['000800:Mod.esp', 'A', ['A', ''], [true, true]],
  ['000801:Mod.esp', 'B', ['B', 'Sword'], [true, true]],
]);

describe('apply script worker source', () => {
  it('iterates records, resolves a short field name and logs', async () => {
    const { handle, logs } = runScript(
      "for await (const r of api.records()) { api.log(r.formKey, JSON.stringify(r.get('Full'))); }",
      { backend: { GetRecordsGrid: () => grid } });
    const s = await handle.done;
    expect(s).toMatchObject({ status: 'completed', visited: 2, errors: 0 });
    expect(logs.map(l => l.text)).toEqual(['000800:Mod.esp ""', '000801:Mod.esp "Sword"']);
  });

  it('dry run produces no SetField RPC end to end', async () => {
    const { handle, calls } = runScript(
      "for await (const r of api.records()) { await r.set('Full', 'New'); }",
      { dryRun: true, backend: { GetRecordsGrid: () => grid, SetField: () => 'bad' } });
    const s = await handle.done;
    expect(calls.some(c => c.method === 'SetField')).toBe(false);
    expect(s).toMatchObject({ status: 'completed', wouldChange: 2, changed: 0 });
  });

  it('a real run sends SetField with the resolved column path', async () => {
    const { handle, calls } = runScript(
      "for await (const r of api.records()) { if (r.canEdit('Full')) await r.set('Full', 'New'); }",
      { backend: { GetRecordsGrid: () => grid, SetField: () => 'ok' } });
    expect(await handle.done).toMatchObject({ changed: 2 });
    expect(calls.filter(c => c.method === 'SetField')[0].args).toEqual(['Mod.esp', '000800:Mod.esp', 'WEAP\\Full', 'New']);
  });

  it('pages through the grid and walks every record type when no signature is given', async () => {
    const grids = vi.fn((_p: unknown, _type: unknown, _l: unknown, offset: unknown) =>
      page(['EDID'], [[`00${String(offset)}:M`, 'x', ['x'], [true]]], 2));
    const { handle, calls } = runScript(
      'let n = 0; for await (const r of api.records()) n++; api.log(n);',
      { signature: '', backend: { GetPluginRecordTypes: () => JSON.stringify(['WEAP (2)', 'ARMO (2)']), GetRecordsGrid: grids } });
    const s = await handle.done;
    expect(s.visited).toBe(4);
    expect(calls.filter(c => c.method === 'GetRecordsGrid').map(c => [c.args[1], c.args[3]]))
      .toEqual([['WEAP', 0], ['WEAP', 1], ['ARMO', 0], ['ARMO', 1]]);
  });

  it('reports a thrown script error with its message', async () => {
    const { handle, logs } = runScript("throw new Error('custom failure');");
    expect(await handle.done).toMatchObject({ status: 'error', message: 'custom failure' });
    expect(logs.at(-1)?.text).toContain('custom failure');
  });

  it('reports a syntax error instead of crashing', async () => {
    const { handle } = runScript('let = ;');
    const s = await handle.done;
    expect(s.status).toBe('error');
    expect(s.message).toMatch(/SyntaxError/);
  });

  it('a backend failure inside the script surfaces as a catchable error', async () => {
    const { handle, logs } = runScript(
      "try { await api.referencedBy('000800:Mod.esp'); } catch (e) { api.log('caught', e.message); }",
      { backend: { GetReferencedBy: () => { throw new Error('PluginNotLoaded'); } } });
    expect(await handle.done).toMatchObject({ status: 'completed', errors: 1 });
    expect(logs.some(l => l.text.startsWith('caught') && l.text.includes('PluginNotLoaded'))).toBe(true);
  });

  it('shadows the network globals on the worker scope', () => {
    const worker = createLoopbackWorker();
    for (const name of ['fetch', 'XMLHttpRequest', 'importScripts', 'WebSocket']) {
      expect(() => (worker.scope[name] as () => void)()).toThrow(/not available in Apply Script/);
    }
    expect(() => new (worker.scope.WebSocket as new () => unknown)()).toThrow(/not available/);
  });

  it('counts only the records the script actually received when it stops iterating early', async () => {
    const { handle } = runScript(
      'for await (const r of api.records()) { break; }',
      { backend: { GetRecordsGrid: () => grid } });
    expect(await handle.done).toMatchObject({ status: 'completed', visited: 1 });
  });

  it('flushes visit counts every 50 records and before the next RPC call, so no count is lost', async () => {
    const messages: Array<{ t: string; n?: number }> = [];
    const rows = Array.from({ length: 120 }, (_, i): [string, string, string[], boolean[]] => [`${i}:Mod.esp`, `R${i}`, [`R${i}`], [true]]);
    const { handle } = runScript(
      'for await (const r of api.records()) {} await api.referencedBy("000800:Mod.esp");',
      { createWorker: code => tapMessages(createLoopbackWorker(code), messages),
        backend: {
          GetRecordsGrid: (_p, _s, limit, offset) => page(['EDID'], rows.slice(Number(offset), Number(offset) + Number(limit)), 120),
          GetReferencedBy: () => '[]',
        } });
    expect(await handle.done).toMatchObject({ status: 'completed', visited: 120 });
    expect(messages.map(m => (m.t === 'visit' ? `visit ${m.n}` : m.t)))
      .toEqual(['call', 'visit 50', 'visit 50', 'visit 20', 'call', 'done']);
  });

  it('logs when a signature has no records and drops non-finite progress', async () => {
    const { handle, logs } = runScript(
      'api.progress(Infinity, 3); for await (const r of api.records()) { api.log(r.formKey); }',
      { backend: { GetRecordsGrid: () => page(['EDID'], []) } });
    expect(await handle.done).toMatchObject({ status: 'completed', visited: 0 });
    expect(logs.map(l => l.text)).toEqual(['No WEAP records in Mod.esp']);
  });
});

describe('apply script extended worker API', () => {
  const matrix = JSON.stringify([
    { Plugin: 'Base.esm', LoadOrder: 0, IsOverride: false, IsWinner: false },
    { Plugin: 'Mod.esp', LoadOrder: 1, IsOverride: true, IsWinner: true },
  ]);
  const tree = (value: string) => JSON.stringify([{ key: 'Full', value }, { key: 'Damage', value: '12.5' }]);

  it('finds a record by EditorID and reads master, winner and typed values by path', async () => {
    const { handle, logs, calls } = runScript(`
      const rec = await api.find('IronSword');
      const master = await rec.master();
      const winner = await rec.winning();
      api.log(rec.plugin, master.plugin, winner.plugin, (await rec.overrides()).length);
      api.log(await master.getNumber('Damage'), await master.getInt('Damage'), await master.getPath('Full'));`, {
      backend: {
        SearchRecords: () => JSON.stringify([{ FormKey: '000800:Base.esm', EditorID: 'IronSword' }, { FormKey: '000800:Base.esm', EditorID: 'IronSword' }]),
        GetRecordDetails: () => JSON.stringify({ FormKey: '000800:Base.esm', Signature: 'WEAP', EditorId: 'IronSword', Winner: 'Mod.esp' }),
        GetRecordPluginMatrix: () => matrix,
        GetRecordTree: () => tree('Sword'),
      },
    });
    expect(await handle.done).toMatchObject({ status: 'completed', errors: 0 });
    expect(logs.map(l => l.text)).toEqual(['Mod.esp Base.esm Mod.esp 1', '12.5  Sword']);
    const search = calls.find(c => c.method === 'SearchRecords');
    expect(search?.args).toEqual(['', '', '', '', 'IronSword', 0]);
  });

  it('find by EditorID skips hits whose EditorID is not an exact case-insensitive match', async () => {
    const { handle, logs } = runScript(`
      const rec = await api.find('ironsword');
      api.log(rec.formKey);
      api.log(String(await api.find('Iron*')));`, {
      backend: {
        SearchRecords: () => JSON.stringify([{ FormKey: '000900:Base.esm', EditorID: 'IronSwordRusty' }, { FormKey: '000800:Base.esm', EditorID: 'IronSword' }]),
        GetRecordDetails: (key: unknown) => JSON.stringify({ FormKey: key, Signature: 'WEAP', EditorId: 'IronSword', Winner: 'Base.esm' }),
      },
    });
    expect(await handle.done).toMatchObject({ status: 'completed', errors: 0 });
    expect(logs.map(l => l.text)).toEqual(['000800:Base.esm', 'null']);
  });

  it('find uses the form filter for a FormKey and returns null when nothing matches', async () => {
    const { handle, logs, calls } = runScript(
      "api.log(String(await api.find('000800:Base.esm')));",
      { backend: { SearchRecords: () => '[]' } });
    await handle.done;
    expect(logs.map(l => l.text)).toEqual(['null']);
    expect(calls[0].args).toEqual(['', '', '000800:Base.esm', '', '', 0]);
  });

  it('search asks for every page of a filtered search and only one of a plain one', async () => {
    const hits = Array.from({ length: 501 }, (_, i) => ({ FormKey: `${i}:Base.esm` }));
    const { handle, logs, calls } = runScript(`
      api.log((await api.search({ editorIdContains: 'Iron' })).length);
      api.log((await api.search('Iron')).length);`,
      { backend: { SearchRecords: (...args: unknown[]) => JSON.stringify(hits.slice(Number(args[5]), Number(args[5]) + 500)) } });
    expect(await handle.done).toMatchObject({ status: 'completed', errors: 0 });
    expect(logs.map(l => l.text)).toEqual(['501', '500']);
    expect(calls.map(c => c.args[5])).toEqual([0, 500, 0]);
  });

  it('copyAsOverride, copyAsNew and createRecord send the guarded RPCs and return handles', async () => {
    const { handle, logs, calls } = runScript(`
      const src = { plugin: 'Base.esm', formKey: '000800:Base.esm', signature: 'WEAP', editorId: 'A' };
      const over = await api.copyAsOverride(src, 'Mod.esp', { overwrite: true });
      const fresh = await src.copyAsNew === undefined ? await api.copyAsNew(src, 'Mod.esp', 'NewA') : null;
      const made = await api.createRecord('Mod.esp', 'KYWD', 'MyKw');
      api.log(over.plugin, fresh.formKey, made.formKey);`, {
      backend: {
        CopyAsOverride: () => 'Copied 000800:Base.esm into Mod.esp',
        CopyAsNewRecord: () => "Copied 000800:Base.esm into Mod.esp as NEW record 000802:Mod.esp ('NewA').",
        CreateRecord: () => JSON.stringify({ formKey: '000803:Mod.esp' }),
      },
    });
    expect(await handle.done).toMatchObject({ status: 'completed', errors: 0, changed: 3 });
    expect(logs.map(l => l.text)).toEqual(['Mod.esp 000802:Mod.esp 000803:Mod.esp']);
    expect(calls[0].args).toEqual(['Base.esm', '000800:Base.esm', 'Mod.esp', true, false]);
    expect(calls[2].args).toEqual(['Mod.esp', 'KYWD', { schema: true, editorId: 'MyKw' }]);
  });

  it('dry run returns placeholders instead of handles and sends nothing', async () => {
    const { handle, logs, calls } = runScript(`
      const made = await api.createRecord('Mod.esp', 'KYWD', 'MyKw');
      const fresh = await api.copyAsNew({ plugin: 'Base.esm', formKey: '000800:Base.esm' }, 'Mod.esp');
      await api.copyAsOverrideMany([{ plugin: 'Base.esm', formKey: '000800:Base.esm' }], 'Mod.esp');
      api.log(made.dryRun, fresh.dryRun);`, { dryRun: true });
    expect(await handle.done).toMatchObject({ wouldChange: 3, errors: 0 });
    expect(logs.at(-1)?.text).toBe('true true');
    expect(calls).toHaveLength(0);
  });

  it('setEditorId, setName, setFlags, list and master helpers send the matching calls', async () => {
    const { handle, calls } = runScript(`
      const rec = { plugin: 'Mod.esp', formKey: '000800:Mod.esp' };
      const h = (await api.copyAsOverride(rec, 'Mod.esp'));
      await h.setEditorId('X'); await h.setName('N'); await h.setFlags({ persistent: true });
      await h.addListItem('KWDA', '000801:Mod.esp'); await h.removeFormListEntry(2);
      await api.addMasters('Mod.esp', ['A.esm', 'B.esm']); await api.createPlugin('Fresh');`, {
      backend: { CopyAsOverride: () => 'ok', SetField: () => 'ok', SetRecordName: () => 'ok', SetRecordFlags: () => 'ok',
        AddListItem: () => 'ok', RemoveFormListEntry: () => 'ok', AddMasters: () => 'ok', CreatePlugin: () => 'ok' },
    });
    expect(await handle.done).toMatchObject({ status: 'completed', errors: 0, changed: 8 });
    expect(calls.map(c => c.method)).toEqual(['CopyAsOverride', 'SetField', 'SetRecordName', 'SetRecordFlags',
      'AddListItem', 'RemoveFormListEntry', 'AddMasters', 'CreatePlugin']);
    expect(calls[1].args).toEqual(['Mod.esp', '000800:Mod.esp', 'EDID', 'X']);
    expect(calls[3].args).toEqual(['Mod.esp', '000800:Mod.esp', true, null, null, null]);
    expect(calls[6].args).toEqual(['Mod.esp', 'A.esm,B.esm']);
    expect(calls[7].args).toEqual(['Fresh.esp']);
  });

  it('rejects an unknown flag name', async () => {
    const { handle, logs } = runScript(
      "await (await api.record('000800:Mod.esp')).setFlags({ persitent: true });",
      { backend: { GetRecordDetails: () => JSON.stringify({ FormKey: '000800:Mod.esp', Signature: 'WEAP', EditorId: '', Winner: 'Mod.esp' }) } });
    expect(await handle.done).toMatchObject({ status: 'error' });
    expect(logs.some(l => l.text.includes('Unknown flag'))).toBe(true);
  });

  it('exportCsv posts a quoted CSV and exportText a text file; the worker writes nothing else', async () => {
    const files: Array<{ name: string; mime: string; text: string }> = [];
    const handle = startRun(
      { code: "api.exportCsv('a.csv', [['x', 'y,z'], ['q\"', 1]]); api.exportCsv('b.csv', [{ a: 1 }, { b: 'two' }]); api.exportText('n.txt', 'hi');",
        plugins: ['Mod.esp'], signature: '', dryRun: true, maxWrites: 10, timeoutMs: 30000, writable: () => true },
      { invoke: async () => '', createWorker: createLoopbackWorker, onLog: () => undefined, onExport: f => files.push(f) });
    await handle.done;
    expect(files.map(f => f.name)).toEqual(['a.csv', 'b.csv', 'n.txt']);
    expect(files[0].text).toBe('x,"y,z"\r\n"q""",1\r\n');
    expect(files[1].text).toBe('a,b\r\n1,\r\n,two\r\n');
    expect(files[2]).toMatchObject({ mime: 'text/plain', text: 'hi' });
  });

  it('every example script is valid and runs in a dry run without a script error', async () => {
    const backend: Record<string, (...a: unknown[]) => unknown> = {
      GetRecordsGrid: () => grid, GetPluginRecordTypes: () => JSON.stringify(['WEAP (2)']),
      SearchRecords: () => '[]', ListMasters: () => JSON.stringify({ masters: [{ name: 'Base.esm' }] }),
      CheckEslEligibility: () => '{}', GetRecordPluginMatrix: () => '[]', GetReferencedBy: () => '[]',
      GetRecordTree: () => '[]', CreateRecord: () => 'x',
    };
    for (const example of EXAMPLE_SCRIPTS) {
      const { handle } = runScript(example.code.replaceAll('MyPatch.esp', 'Mod.esp'), { dryRun: true, backend });
      const summary = await handle.done;
      expect(summary.status, example.name + ': ' + summary.message).not.toBe('error');
    }
  });
});
