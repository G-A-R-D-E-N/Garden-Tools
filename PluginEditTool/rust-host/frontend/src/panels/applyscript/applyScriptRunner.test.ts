import { afterEach, describe, expect, it, vi } from 'vitest';
import { createScriptInvoke } from './applyScriptHost';
import { clampInt, normalizePluginName, startRun, CALL_ALLOWLIST, MAX_EXPORTS, SETTLE_GRACE_MS, WRITE_CALLS, type LogLine, type RunDeps, type RunOptions, type WorkerLike } from './applyScriptRunner';

function fakeWorker() {
  const sent: Array<Record<string, unknown>> = [];
  const worker: WorkerLike & { terminated: boolean; emit(m: unknown): void } = {
    terminated: false, onmessage: null, onerror: null,
    postMessage: m => { sent.push(m as Record<string, unknown>); },
    terminate() { worker.terminated = true; },
    emit(m) { worker.onmessage?.({ data: m }); },
  };
  return { worker, sent };
}

const setField = (id: number, plugin = 'Mod.esp') =>
  ({ t: 'call', id, method: 'SetField', args: [plugin, '000800:Mod.esp', 'WEAP\\Full', 'X'] });

function setup(over: Partial<RunOptions> = {}, invoke: RunDeps['invoke'] = vi.fn(async () => 'ok')) {
  const { worker, sent } = fakeWorker();
  const logs: LogLine[] = [];
  const handle = startRun(
    { code: '', plugins: ['Mod.esp'], signature: '', dryRun: false, maxWrites: 100, timeoutMs: 60000,
      writable: p => p === 'Mod.esp', ...over },
    { invoke, createWorker: () => worker, onLog: l => logs.push(l) });
  return { worker, sent, logs, handle, invoke };
}

afterEach(() => vi.useRealTimers());

describe('apply script run protocol', () => {
  it('rejects a call that is not on the allowlist without invoking the backend', async () => {
    const { worker, sent, handle, invoke } = setup();
    worker.emit({ t: 'call', id: 1, method: 'RenumberFormId', args: ['Mod.esp', '000800:Mod.esp', '000900'] });
    worker.emit({ t: 'call', id: 2, method: 'constructor', args: [] });
    worker.emit({ t: 'call', id: 3, method: 'SavePlugin', args: ['Mod.esp', ''] });
    worker.emit({ t: 'call', id: 4, method: '__proto__', args: [] });
    worker.emit({ t: 'call', id: 5, method: 'toString', args: [] });
    expect(invoke).not.toHaveBeenCalled();
    expect(sent.filter(m => m.t === 'fail').map(m => m.id)).toEqual([1, 2, 3, 4, 5]);
    expect(String(sent.filter(m => m.t === 'fail')[2].message)).toContain('SavePlugin');
    handle.stop();
    expect((await handle.done).errors).toBe(5);
  });

  it('rejects allowlisted calls with the wrong argument shape', () => {
    const { worker, sent, invoke } = setup();
    worker.emit({ t: 'call', id: 1, method: 'SetField', args: ['Mod.esp', 'x', 'y'] });
    worker.emit({ t: 'call', id: 2, method: 'GetRecordsGrid', args: ['Mod.esp', 'WEAP', '200', 0] });
    expect(invoke).not.toHaveBeenCalled();
    expect(sent.filter(m => m.t === 'fail')).toHaveLength(2);
  });

  it('dry run logs the intended write and never calls SetField', async () => {
    const { worker, sent, logs, handle, invoke } = setup({ dryRun: true });
    worker.emit(setField(1));
    worker.emit({ t: 'done' });
    const summary = await handle.done;
    expect(invoke).not.toHaveBeenCalled();
    expect(sent).toContainEqual({ t: 'result', id: 1, value: 'dry-run' });
    expect(logs[0].level).toBe('dry');
    expect(summary).toMatchObject({ status: 'completed', changed: 0, wouldChange: 1, dryRun: true });
  });

  it('refuses a write to a read-only plugin with a clear message, even in a dry run', async () => {
    const { worker, sent, handle, invoke } = setup({ dryRun: true, plugins: ['Mod.esp', 'Fallout4.esm'] });
    worker.emit(setField(1, 'Fallout4.esm'));
    expect(invoke).not.toHaveBeenCalled();
    expect(String(sent.find(m => m.t === 'fail')?.message)).toMatch(/Fallout4\.esm is read-only/);
    handle.stop();
    expect((await handle.done).errors).toBe(1);
  });

  it('a real write goes through invoke; a failing write counts an error and the run continues', async () => {
    const invoke = vi.fn<(m: string, a: unknown[]) => Promise<unknown>>()
      .mockResolvedValueOnce('ok').mockRejectedValueOnce(new Error('PluginReadOnly'));
    const { worker, sent, handle } = setup({}, invoke);
    worker.emit(setField(1));
    worker.emit(setField(2));
    await vi.waitFor(() => expect(sent.filter(m => m.t === 'result' || m.t === 'fail')).toHaveLength(2));
    worker.emit({ t: 'done' });
    const summary = await handle.done;
    expect(invoke).toHaveBeenCalledTimes(2);
    expect(summary).toMatchObject({ changed: 1, errors: 1, status: 'completed' });
    expect(String(sent.find(m => m.t === 'fail')?.message)).toContain('PluginReadOnly');
  });

  it('Stop terminates the worker, reports stopped and ignores later messages', async () => {
    const { worker, handle, invoke } = setup();
    handle.stop();
    worker.emit(setField(1));
    const summary = await handle.done;
    expect(worker.terminated).toBe(true);
    expect(summary.status).toBe('stopped');
    expect(invoke).not.toHaveBeenCalled();
  });

  it('Stop still counts a write that was already in flight', async () => {
    let release: (v: string) => void = () => undefined;
    const invoke = vi.fn(() => new Promise<string>(r => { release = r; }));
    const { worker, handle } = setup({}, invoke);
    worker.emit(setField(1));
    handle.stop();
    release('ok');
    expect(await handle.done).toMatchObject({ status: 'stopped', changed: 1 });
  });

  it('a script exception is reported with its message and does not throw', async () => {
    const { worker, logs, handle } = setup();
    worker.emit({ t: 'error', message: 'boom is not defined' });
    const summary = await handle.done;
    expect(summary).toMatchObject({ status: 'error', message: 'boom is not defined', errors: 1 });
    expect(logs.at(-1)?.text).toContain('boom is not defined');
    expect(worker.terminated).toBe(true);
  });

  it('a worker crash is reported as an error', async () => {
    const { worker, handle } = setup();
    worker.onerror?.({ message: 'Uncaught SyntaxError' });
    expect(await handle.done).toMatchObject({ status: 'error', message: 'Uncaught SyntaxError' });
  });

  it('stops a runaway script on timeout from the main thread', async () => {
    vi.useFakeTimers();
    const { worker, handle } = setup({ timeoutMs: 5000 });
    vi.advanceTimersByTime(5000);
    const summary = await handle.done;
    expect(worker.terminated).toBe(true);
    expect(summary.status).toBe('timeout');
  });

  it('stops the run when the write cap is reached, dry run included', async () => {
    const { worker, handle, invoke } = setup({ maxWrites: 2, dryRun: true });
    worker.emit(setField(1));
    worker.emit(setField(2));
    worker.emit(setField(3));
    const summary = await handle.done;
    expect(summary).toMatchObject({ status: 'cap', wouldChange: 2 });
    expect(worker.terminated).toBe(true);
    expect(invoke).not.toHaveBeenCalled();
  });

  it('clamps a write cap above 1,000,000 to 1,000,000 and stops the run there', async () => {
    const worker: WorkerLike = { onmessage: null, onerror: null, postMessage: () => undefined, terminate: () => undefined };
    const handle = startRun(
      { code: '', plugins: ['Mod.esp'], signature: '', dryRun: true, maxWrites: 5_000_000, timeoutMs: 60000, writable: () => true },
      { invoke: async () => 'ok', createWorker: () => worker, onLog: () => undefined });
    for (let id = 1; id <= 1_000_001; id++) worker.onmessage?.({ data: setField(id) });
    expect(await handle.done).toMatchObject({
      status: 'cap', wouldChange: 1_000_000, message: 'Stopped: write cap of 1000000 reached',
    });
  }, 30000);

  it('counts visited records and ignores malformed counts', async () => {
    const { worker, handle } = setup();
    worker.emit({ t: 'visit', n: 200 });
    worker.emit({ t: 'visit', n: -5 });
    worker.emit({ t: 'visit', n: 'many' });
    worker.emit({ t: 'done' });
    expect((await handle.done).visited).toBe(200);
  });

  it('reports a worker that cannot be created instead of throwing', async () => {
    const handle = startRun(
      { code: '', plugins: [], signature: '', dryRun: true, maxWrites: 1, timeoutMs: 1000, writable: () => true },
      { invoke: async () => '', createWorker: () => { throw new Error('no Worker'); }, onLog: () => undefined });
    expect(await handle.done).toMatchObject({ status: 'error', errors: 1 });
  });

  it('refuses a write to an editable plugin that was not picked for this run', async () => {
    const { worker, sent, handle, invoke } = setup({ writable: () => true });
    worker.emit(setField(1, 'Other.esp'));
    expect(invoke).not.toHaveBeenCalled();
    expect(String(sent.find(m => m.t === 'fail')?.message)).toMatch(/Other\.esp was not selected/);
    worker.emit(setField(2, 'mod.ESP'));
    worker.emit({ t: 'done' });
    expect(await handle.done).toMatchObject({ changed: 1, errors: 1 });
  });

  it('clamps nonsense limits: NaN timeout falls back to 60 s and a write cap of 0 becomes 1', async () => {
    expect(clampInt(Number.NaN, 1, 10, 7)).toBe(7);
    expect(clampInt(-5, 1, 10, 7)).toBe(1);
    expect(clampInt(1e12, 1, 10, 7)).toBe(10);
    vi.useFakeTimers();
    const t = setup({ timeoutMs: Number.NaN });
    vi.advanceTimersByTime(59000);
    expect(t.worker.terminated).toBe(false);
    vi.advanceTimersByTime(1000);
    expect((await t.handle.done).message).toContain('60 s');
    const c = setup({ maxWrites: 0, dryRun: true });
    c.worker.emit(setField(1));
    c.worker.emit(setField(2));
    expect(await c.handle.done).toMatchObject({ status: 'cap', wouldChange: 1 });
  });

  it('caps a huge timeout at 24 hours', async () => {
    vi.useFakeTimers();
    const { handle } = setup({ timeoutMs: 1e15 });
    vi.advanceTimersByTime(86400 * 1000);
    expect((await handle.done).message).toContain('86400 s');
  });

  it('resolves after a short grace when an in-flight call hangs, and late results still update the counts', async () => {
    vi.useFakeTimers();
    let release: (v: string) => void = () => undefined;
    const invoke = vi.fn(() => new Promise<string>(r => { release = r; }));
    const { worker, handle } = setup({}, invoke);
    worker.emit(setField(1));
    handle.stop();
    await vi.advanceTimersByTimeAsync(SETTLE_GRACE_MS);
    const summary = await handle.done;
    expect(summary).toMatchObject({ status: 'stopped', changed: 0 });
    release('ok');
    await vi.advanceTimersByTimeAsync(0);
    expect(summary.changed).toBe(1);
  });

  it('ignores non-finite progress and truncates very long log lines', async () => {
    const onProgress = vi.fn();
    const { worker } = fakeWorker();
    const logs: LogLine[] = [];
    const handle = startRun(
      { code: '', plugins: [], signature: '', dryRun: true, maxWrites: 1, timeoutMs: 1000, writable: () => true },
      { invoke: async () => '', createWorker: () => worker, onLog: l => logs.push(l), onProgress });
    worker.emit({ t: 'progress', done: Infinity, total: 5 });
    worker.emit({ t: 'progress', done: 1, total: Number.NaN });
    worker.emit({ t: 'progress', done: 2, total: 5 });
    worker.emit({ t: 'log', text: 'x'.repeat(50000) });
    handle.stop();
    expect(onProgress).toHaveBeenCalledTimes(1);
    expect(onProgress).toHaveBeenCalledWith(2, 5);
    expect(logs[0].text.length).toBeLessThan(2100);
    expect(logs[0].text.endsWith('(truncated)')).toBe(true);
  });
});

const call = (id: number, method: string, args: unknown[]) => ({ t: 'call', id, method, args });
const COPY = ['Fallout4.esm', '000800:Fallout4.esm', 'Mod.esp', false, false];

describe('apply script write guard for the extended API', () => {
  it('every write method has a plugin argument the guard can read', () => {
    for (const [method, index] of Object.entries(WRITE_CALLS)) {
      expect(CALL_ALLOWLIST[method][index], method).toBe('s');
    }
  });

  it('copies need the TARGET plugin selected and editable; the source may be any plugin', async () => {
    const { worker, sent, invoke, handle } = setup({ plugins: ['Mod.esp'], writable: p => p === 'Mod.esp' });
    worker.emit(call(1, 'CopyAsOverride', COPY));
    worker.emit(call(2, 'CopyAsOverride', ['Mod.esp', '000800:Mod.esp', 'Other.esp', false, false]));
    worker.emit(call(3, 'CopyAsOverride', ['Mod.esp', '000800:Mod.esp', 'Fallout4.esm', false, false]));
    worker.emit(call(4, 'CopyAsNewRecord', ['Fallout4.esm', '000800:Fallout4.esm', 'Other.esp', 'X']));
    await vi.waitFor(() => expect(sent).toHaveLength(4));
    expect(invoke).toHaveBeenCalledTimes(1);
    expect(sent.filter(m => m.t === 'fail').map(m => String(m.message))).toEqual([
      expect.stringMatching(/Other\.esp was not selected/),
      expect.stringMatching(/Fallout4\.esm was not selected/),
      expect.stringMatching(/Other\.esp was not selected/),
    ]);
    handle.stop();
    expect(await handle.done).toMatchObject({ changed: 1, errors: 3 });
  });

  it('refuses a read-only target even when it is selected', async () => {
    const { worker, sent, invoke, handle } = setup({ plugins: ['Mod.esp', 'Fallout4.esm'], writable: p => p === 'Mod.esp' });
    worker.emit(call(1, 'DeleteRecord', ['Fallout4.esm', '000800:Fallout4.esm']));
    worker.emit(call(2, 'CreateRecord', ['Fallout4.esm', 'KYWD', { schema: true, editorId: 'X' }]));
    expect(invoke).not.toHaveBeenCalled();
    expect(sent.filter(m => m.t === 'fail')).toHaveLength(2);
    handle.stop();
    await handle.done;
  });

  it.each([
    ['SetRecordName', ['Other.esp', '000800:Mod.esp', 'Name']],
    ['SetRecordFlags', ['Other.esp', '000800:Mod.esp', true, null, null, null]],
    ['AddListItem', ['Other.esp', '000800:Mod.esp', 'KWDA', '000801:Mod.esp']],
    ['RemoveListItem', ['Other.esp', '000800:Mod.esp', 'KWDA', '000801:Mod.esp']],
    ['InsertFormLinkListElement', ['Other.esp', '000800:Mod.esp', 'KWDA', 0, '000801:Mod.esp']],
    ['RemoveFormLinkListElement', ['Other.esp', '000800:Mod.esp', 'KWDA', 0]],
    ['AddFormListEntry', ['Other.esp', '000800:Mod.esp', '000801:Mod.esp']],
    ['RemoveFormListEntry', ['Other.esp', '000800:Mod.esp', 0]],
    ['AddMasters', ['Other.esp', 'Fallout4.esm']],
    ['CleanUnusedMasters', ['Other.esp', true]],
    ['CopyAsOverrideMany', ['[{"source":"A.esm","formKey":"000800:A.esm"}]', 'Other.esp', false, false]],
  ])('%s is refused for a plugin that was not selected', async (method, args) => {
    const { worker, sent, invoke, handle } = setup();
    worker.emit(call(1, method, args as unknown[]));
    expect(invoke).not.toHaveBeenCalled();
    expect(String(sent.find(m => m.t === 'fail')?.message)).toMatch(/Other\.esp was not selected/);
    handle.stop();
    await handle.done;
  });

  it('CleanUnusedMasters without apply is a read preview and is not guarded or counted', async () => {
    const { worker, invoke, handle } = setup({ maxWrites: 1 });
    worker.emit(call(1, 'CleanUnusedMasters', ['Other.esp', false]));
    await vi.waitFor(() => expect(invoke).toHaveBeenCalledTimes(1));
    worker.emit({ t: 'done' });
    expect(await handle.done).toMatchObject({ status: 'completed', changed: 0, errors: 0 });
  });

  it('dry run logs every new write kind, calls nothing and counts it', async () => {
    const { worker, logs, invoke, handle } = setup({ dryRun: true });
    worker.emit(call(1, 'CopyAsOverride', COPY));
    worker.emit(call(2, 'CopyAsNewRecord', ['Fallout4.esm', '000800:Fallout4.esm', 'Mod.esp', 'NewId']));
    worker.emit(call(3, 'CreateRecord', ['Mod.esp', 'KYWD', { schema: true, editorId: 'K' }]));
    worker.emit(call(4, 'DeleteRecord', ['Mod.esp', '000800:Mod.esp']));
    worker.emit(call(5, 'SetRecordName', ['Mod.esp', '000800:Mod.esp', 'N']));
    worker.emit(call(6, 'CleanUnusedMasters', ['Mod.esp', true]));
    worker.emit({ t: 'done' });
    const summary = await handle.done;
    expect(invoke).not.toHaveBeenCalled();
    expect(summary).toMatchObject({ wouldChange: 6, changed: 0, errors: 0 });
    expect(logs.filter(l => l.level === 'dry')).toHaveLength(6);
  });

  it('the write cap counts every kind of write', async () => {
    const { worker, invoke, handle } = setup({ maxWrites: 2 });
    worker.emit(call(1, 'DeleteRecord', ['Mod.esp', '000800:Mod.esp']));
    worker.emit(call(2, 'SetRecordName', ['Mod.esp', '000800:Mod.esp', 'N']));
    worker.emit(call(3, 'AddMasters', ['Mod.esp', 'Fallout4.esm']));
    const summary = await handle.done;
    expect(summary).toMatchObject({ status: 'cap' });
    expect(invoke).toHaveBeenCalledTimes(2);
  });

  it('CopyAsOverrideMany counts one write per item and stops before a batch crosses the cap', async () => {
    const batch = (n: number) => JSON.stringify(Array.from({ length: n }, (_, i) => ({ source: 'A.esm', formKey: `00080${i}:A.esm` })));
    const { worker, invoke, handle } = setup({ maxWrites: 5, dryRun: true });
    worker.emit(call(1, 'CopyAsOverrideMany', [batch(3), 'Mod.esp', false, false]));
    worker.emit(call(2, 'CopyAsOverrideMany', [batch(3), 'Mod.esp', false, false]));
    const summary = await handle.done;
    expect(summary).toMatchObject({ status: 'cap', wouldChange: 3 });
    expect(invoke).not.toHaveBeenCalled();
  });

  it('CopyAsOverrideMany counts the records the host says it copied', async () => {
    const replies = [{ ok: 0, requiresOverwrite: true }, { ok: 1, failed: 1 }];
    const { worker, sent, handle } = setup({}, vi.fn(async () => JSON.stringify(replies.shift())));
    const items = JSON.stringify([{ source: 'A.esm', formKey: '000800:A.esm' }, { source: 'A.esm', formKey: '000801:A.esm' }]);
    worker.emit(call(1, 'CopyAsOverrideMany', [items, 'Mod.esp', false, false]));
    worker.emit(call(2, 'CopyAsOverrideMany', [items, 'Mod.esp', true, false]));
    await vi.waitFor(() => expect(sent.filter(m => m.t === 'result')).toHaveLength(2));
    worker.emit({ t: 'done' });
    expect(await handle.done).toMatchObject({ changed: 1 });
  });

  it('a single CopyAsOverride refused with EXISTS or LOSES counts as no change', async () => {
    const replies = ['EXISTS: Mod.esp already contains 000800:Fallout4.esm.', 'LOSES: Mod.esp loads before Other.esm.', 'Copied 000800:Fallout4.esm as override in Mod.esp.'];
    const { worker, sent, handle } = setup({}, vi.fn(async () => replies.shift()));
    worker.emit(call(1, 'CopyAsOverride', COPY));
    worker.emit(call(2, 'CopyAsOverride', COPY));
    worker.emit(call(3, 'CopyAsOverride', COPY));
    await vi.waitFor(() => expect(sent.filter(m => m.t === 'result')).toHaveLength(3));
    worker.emit({ t: 'done' });
    expect(await handle.done).toMatchObject({ changed: 1, errors: 0 });
  });

  it('CopyAsOverrideMany rejects an items list that is not a non-empty JSON array', () => {
    const { worker, sent, invoke } = setup();
    worker.emit(call(1, 'CopyAsOverrideMany', ['not json', 'Mod.esp', false, false]));
    worker.emit(call(2, 'CopyAsOverrideMany', ['[]', 'Mod.esp', false, false]));
    worker.emit(call(3, 'CopyAsOverrideMany', ['{}', 'Mod.esp', false, false]));
    expect(invoke).not.toHaveBeenCalled();
    expect(sent.filter(m => m.t === 'fail')).toHaveLength(3);
  });

  it('a plugin made by CreatePlugin can be written to without being selected, and only after it succeeds', async () => {
    const invoke = vi.fn<(m: string, a: unknown[]) => Promise<unknown>>(
      async m => (m === 'CreatePlugin' ? 'Created Fresh.esp in C:/patches' : 'ok'));
    const { worker, sent, handle } = setup({ writable: () => false }, invoke);
    worker.emit(call(1, 'CopyAsOverride', ['Fallout4.esm', '000800:Fallout4.esm', 'Fresh.esp', false, false]));
    worker.emit(call(2, 'CreatePlugin', ['Fresh']));
    await vi.waitFor(() => expect(sent.filter(m => m.t === 'result')).toHaveLength(1));
    worker.emit(call(3, 'CopyAsOverride', ['Fallout4.esm', '000800:Fallout4.esm', 'fresh.ESP', false, false]));
    await vi.waitFor(() => expect(sent.filter(m => m.t !== 'run')).toHaveLength(3));
    const replies = sent.filter(m => m.t !== 'run');
    expect(replies[0]).toMatchObject({ t: 'fail', id: 1 });
    expect(replies[2]).toMatchObject({ t: 'result', id: 3 });
    expect(invoke.mock.calls.map(c => c[0])).toEqual(['CreatePlugin', 'CopyAsOverride']);
    handle.stop();
    await handle.done;
  });

  it('a failed CreatePlugin does not unlock its name', async () => {
    const invoke = vi.fn<(m: string, a: unknown[]) => Promise<unknown>>().mockRejectedValueOnce(new Error('PluginAlreadyLoaded'));
    const { worker, sent, handle } = setup({ writable: () => false }, invoke);
    worker.emit(call(1, 'CreatePlugin', ['Fallout4.esm']));
    await vi.waitFor(() => expect(sent.filter(m => m.t === 'fail')).toHaveLength(1));
    worker.emit(call(2, 'DeleteRecord', ['Fallout4.esm', '000800:Fallout4.esm']));
    expect(sent.filter(m => m.t === 'fail').map(m => m.id)).toEqual([1, 2]);
    handle.stop();
    await handle.done;
  });

  it('a CreatePlugin that only opens an existing plugin does not unlock it, dry run included', async () => {
    const real = setup({ writable: () => false }, vi.fn(async () => 'Opened the existing Old.esp in C:/patches'));
    real.worker.emit(call(1, 'CreatePlugin', ['Old.esp']));
    await vi.waitFor(() => expect(real.sent.filter(m => m.t === 'result')).toHaveLength(1));
    real.worker.emit(call(2, 'DeleteRecord', ['Old.esp', '000800:Old.esp']));
    expect(real.sent.filter(m => m.t === 'fail').map(m => m.id)).toEqual([2]);
    real.handle.stop();
    const dry = setup({ dryRun: true, exists: name => name === 'Old.esp' });
    dry.worker.emit(call(1, 'CreatePlugin', ['Old.esp']));
    dry.worker.emit(call(2, 'DeleteRecord', ['Old.esp', '000800:Old.esp']));
    expect(dry.sent.filter(m => m.t === 'fail').map(m => m.id)).toEqual([2]);
    dry.handle.stop();
    await dry.handle.done;
  });

  it('refuses a CreateRecord payload field the host would drop, even in a dry run', async () => {
    const { worker, sent, invoke, handle } = setup({ dryRun: true });
    worker.emit(call(1, 'CreateRecord', ['Mod.esp', 'GLOB', { schema: true, value: 1 }]));
    worker.emit(call(2, 'CreateRecord', ['Mod.esp', 'KYWD', { editorId: 'K', x: 1 }]));
    worker.emit(call(3, 'CreateRecord', ['Mod.esp', 'CELL', { editorId: 'C', x: 1, y: 2 }]));
    worker.emit({ t: 'done' });
    expect(await handle.done).toMatchObject({ wouldChange: 1, errors: 2 });
    expect(String(sent.find(m => m.t === 'fail')?.message)).toContain('payload field value');
    expect(invoke).not.toHaveBeenCalled();
  });

  it('a dry-run CreatePlugin lets the rest of the dry run target the new plugin', async () => {
    const { worker, invoke, handle } = setup({ dryRun: true });
    worker.emit(call(1, 'CreatePlugin', ['Fresh.esp']));
    worker.emit(call(2, 'CreateRecord', ['Fresh.esp', 'KYWD', { schema: true }]));
    worker.emit({ t: 'done' });
    expect(await handle.done).toMatchObject({ wouldChange: 2, errors: 0 });
    expect(invoke).not.toHaveBeenCalled();
  });

  it('normalizes a plugin name like the native backend', () => {
    expect(normalizePluginName('Fresh')).toBe('Fresh.esp');
    expect(normalizePluginName('Fresh.ESL')).toBe('Fresh.ESL');
  });

  it('checks argument shapes for the new calls', () => {
    const { worker, sent, invoke } = setup();
    worker.emit(call(1, 'CreateRecord', ['Mod.esp', 'KYWD', 'not an object']));
    worker.emit(call(2, 'CreateRecord', ['Mod.esp', 'KYWD', [1]]));
    worker.emit(call(3, 'CopyAsOverride', ['A.esm', 'k', 'Mod.esp', 'yes', false]));
    worker.emit(call(4, 'SetRecordFlags', ['Mod.esp', 'k', 1, null, null, null]));
    worker.emit(call(5, 'AddFormListEntry', ['Mod.esp', 'k', 'e', '3']));
    worker.emit(call(6, 'CreatePlugin', ['  ']));
    worker.emit(call(7, 'CreatePlugin', []));
    expect(invoke).not.toHaveBeenCalled();
    expect(sent.filter(m => m.t === 'fail')).toHaveLength(7);
  });

  it('accepts optional trailing arguments', async () => {
    const { worker, sent, handle } = setup({ dryRun: true });
    worker.emit(call(1, 'AddFormListEntry', ['Mod.esp', 'k', 'e']));
    worker.emit(call(2, 'AddFormListEntry', ['Mod.esp', 'k', 'e', 0]));
    worker.emit(call(3, 'SetRecordFlags', ['Mod.esp', 'k']));
    expect(sent.filter(m => m.t === 'fail')).toHaveLength(0);
    handle.stop();
    await handle.done;
  });

  it('read calls need no plugin selection and are not counted as writes', async () => {
    const { worker, invoke, handle } = setup({ maxWrites: 1 });
    for (const [i, [method, args]] of ([
      ['GetRecordPluginMatrix', ['000800:Mod.esp']], ['GetRecordTree', ['Other.esp', '000800:Mod.esp']],
      ['GetRecordDetails', ['000800:Mod.esp']], ['SearchRecords', ['a', 'WEAP', '', '', '']],
      ['ListMasters', ['Other.esp']], ['CheckEslEligibility', ['Other.esp']], ['GetFormListEntries', ['Other.esp', 'k']],
    ] as Array<[string, unknown[]]>).entries()) worker.emit(call(i + 1, method, args));
    await vi.waitFor(() => expect(invoke).toHaveBeenCalledTimes(7));
    worker.emit({ t: 'done' });
    expect(await handle.done).toMatchObject({ status: 'completed', changed: 0, errors: 0 });
  });
});

describe('apply script host calls', () => {
  const formList = JSON.stringify({
    Type: 'FLST', Plugins: ['Base.esm', 'Mod.esp'], Flags: [0, 0x400], Rows: [
      { Field: 'FLST\\Items[0]', Values: ['000801:Base.esm', '000802:Base.esm'] },
      { Field: 'FLST\\Items[1]', Values: ['000802:Base.esm', '000801:Base.esm'] },
    ],
  });
  const key = '000800:Base.esm';

  function host() {
    const ok = async () => 'ok';
    const backend = {
      GetConflictMatrix: vi.fn(async () => formList), GetEditStamp: vi.fn(async () => '1:0'),
      RemoveFormLinkListElement: vi.fn(ok), SetRecordFlags: vi.fn(ok), SetRecordEditorId: vi.fn(ok), SetField: vi.fn(ok),
      GetRecordsGrid: vi.fn(async () => JSON.stringify({
        columns: ['FormKey', 'Name'], total: 1,
        rows: [{ formKey: key, editorId: 'Gun', cells: [key, 'Pipe'], editable: [false, false] }],
      })),
    };
    return { backend, invoke: createScriptInvoke(backend, undefined, () => true) };
  }

  it('sends an EditorID change to its own host operation', async () => {
    const { backend, invoke } = host();
    await invoke('SetField', ['Mod.esp', key, 'EDID', 'New']);
    expect(backend.SetRecordEditorId).toHaveBeenCalledWith('Mod.esp', key, 'New');
    expect(backend.SetField).not.toHaveBeenCalled();
  });

  it('removes a list item at its position in the target version, under the edit stamp', async () => {
    const { backend, invoke } = host();
    await invoke('RemoveListItem', ['Mod.esp', key, 'FLST\\Items', '000801:base.esm']);
    expect(backend.RemoveFormLinkListElement).toHaveBeenCalledWith('Mod.esp', key, 'FLST\\Items', 1, '1:0');
  });

  it('changes only the flag bits the script named', async () => {
    const { backend, invoke } = host();
    await invoke('SetRecordFlags', ['Mod.esp', key, null, null, true, null]);
    expect(backend.SetRecordFlags).toHaveBeenCalledWith('Mod.esp', key, 0xc00, '1:0');
  });

  it('refuses a bad form list index and a plugin that does not have the record', async () => {
    const { backend, invoke } = host();
    await expect(invoke('RemoveFormListEntry', ['Mod.esp', key, -1])).rejects.toThrow(/non-negative index/);
    await expect(invoke('RemoveFormListEntry', ['Other.esp', key, 0])).rejects.toThrow(/not present in Other\.esp/);
    expect(backend.RemoveFormLinkListElement).not.toHaveBeenCalled();
  });

  it('asks for every match of a plain search and one offset page of a filtered one', async () => {
    const SearchRecords = vi.fn(async () => '[]');
    const invoke = createScriptInvoke({ SearchRecords }, undefined, () => true);
    await invoke('SearchRecords', ['a', 'WEAP', '', '', '', 0]);
    await invoke('SearchRecords', ['', 'WEAP', '', 'Iron', '', 500]);
    expect(SearchRecords.mock.calls).toEqual([
      ['a', 'WEAP', '', '', '', '', '', '', Number.MAX_SAFE_INTEGER],
      ['', 'WEAP', '', 'Iron', '', '', '', '', 500, '', false, '', '', false, false, 500],
    ]);
  });

  it('names the grid full-name column by its field path and keeps EDID', async () => {
    const { invoke } = host();
    expect(await invoke('GetRecordsGrid', ['Mod.esp', 'WEAP', 200, 0])).toMatchObject({
      columns: ['EDID', 'FormKey', 'WEAP\\Full'],
      rows: [{ cells: ['Gun', key, 'Pipe'], editable: [true, false, true] }],
    });
  });
});

describe('apply script exports', () => {
  const exportMsg = (name: string, text: string) => ({ t: 'export', name, mime: 'text/csv', text });

  it('hands a file to the host and never touches the backend', async () => {
    const files: unknown[] = [];
    const { worker } = fakeWorker();
    const invoke = vi.fn(async () => 'ok');
    const handle = startRun(
      { code: '', plugins: [], signature: '', dryRun: true, maxWrites: 1, timeoutMs: 1000, writable: () => true },
      { invoke, createWorker: () => worker, onLog: () => undefined, onExport: f => files.push(f) });
    worker.emit(exportMsg('a.csv', 'x,y'));
    worker.emit({ t: 'export', name: 5, mime: 'text/csv', text: 'x' });
    handle.stop();
    await handle.done;
    expect(files).toEqual([{ name: 'a.csv', mime: 'text/csv', text: 'x,y' }]);
    expect(invoke).not.toHaveBeenCalled();
  });

  it('refuses the file after the count limit and a file over the size limit', async () => {
    const files: unknown[] = [];
    const logs: LogLine[] = [];
    const { worker } = fakeWorker();
    const handle = startRun(
      { code: '', plugins: [], signature: '', dryRun: true, maxWrites: 1, timeoutMs: 1000, writable: () => true },
      { invoke: async () => '', createWorker: () => worker, onLog: l => logs.push(l), onExport: f => files.push(f) });
    for (let i = 0; i < MAX_EXPORTS + 2; i++) worker.emit(exportMsg(`f${i}.csv`, 'x'));
    expect(files).toHaveLength(MAX_EXPORTS);
    expect(logs.filter(l => l.level === 'error')).toHaveLength(2);
    handle.stop();
    await handle.done;
  });
});
