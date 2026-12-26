import { describe, expect, it, vi } from 'vitest';
import type { ScriptHost } from '../../core/hosts/script';
import { startLuaRun, summaryLine, type LuaRunOptions, type LuaSummary } from './luaRunner';

const options: LuaRunOptions = {
  source: 'x', name: 's', sourcePlugin: 'A.esp', targetPlugin: 'B.esp', signatures: [], formKeys: [],
  dryRun: true, save: false, maxWrites: 5, timeLimitSeconds: 9,
};
const summary: LuaSummary = { status: 'completed', error: '', processed: 2, writes: 0, wouldChange: 2, dryRun: true, saved: [] };

function host(polls: unknown[]): ScriptHost {
  let i = 0;
  return {
    Start: vi.fn(async () => JSON.stringify({ runId: 'run-1' })),
    Poll: vi.fn(async () => polls[Math.min(i++, polls.length - 1)]),
    Stop: vi.fn(async () => ({ stopping: true })),
    ListScripts: vi.fn(), ReadScript: vi.fn(), SaveScript: vi.fn(), DeleteScript: vi.fn(),
  } as unknown as ScriptHost;
}

describe('startLuaRun', () => {
  it('passes the options, streams new lines by cursor and resolves with the summary', async () => {
    const h = host([
      { running: true, cursor: 1, lines: ['a'], progress: { done: 1, total: 2 } },
      { running: false, cursor: 2, lines: ['b'], summary },
    ]);
    const lines: string[] = [];
    const result = await startLuaRun(h, options, { onLog: l => lines.push(...l), onProgress: vi.fn() }, 1).done;
    expect(result).toEqual(summary);
    expect(lines).toEqual(['a', 'b']);
    expect(h.Start).toHaveBeenCalledWith(options);
    expect(h.Poll).toHaveBeenNthCalledWith(2, 'run-1', 1);
  });

  it('stop calls Stop with the run id', async () => {
    const h = host([{ running: true, cursor: 0, lines: [] }, { running: false, cursor: 0, lines: [], summary: { ...summary, status: 'stopped' } }]);
    const handle = startLuaRun(h, options, { onLog: vi.fn(), onProgress: vi.fn() }, 1);
    await vi.waitFor(() => expect(h.Poll).toHaveBeenCalled());
    handle.stop();
    expect((await handle.done).status).toBe('stopped');
    expect(h.Stop).toHaveBeenCalledWith('run-1');
  });

  it('turns a host failure into a failed summary', async () => {
    const h = host([]);
    (h.Start as ReturnType<typeof vi.fn>).mockRejectedValue(new Error('ScriptBusy: A script is already running'));
    const result = await startLuaRun(h, options, { onLog: vi.fn(), onProgress: vi.fn() }, 1).done;
    expect(result.status).toBe('failed');
    expect(result.error).toContain('ScriptBusy');
  });

  it('stops the host run when polling fails so it does not keep running', async () => {
    const h = host([]);
    (h.Poll as ReturnType<typeof vi.fn>).mockRejectedValue(new Error('bridge lost'));
    const result = await startLuaRun(h, options, { onLog: vi.fn(), onProgress: vi.fn() }, 1).done;
    expect(result.status).toBe('failed');
    expect(result.error).toContain('bridge lost');
    expect(h.Stop).toHaveBeenCalledWith('run-1');
  });
});

describe('summaryLine', () => {
  it('says dry run results would change and real results need saving', () => {
    expect(summaryLine(summary)).toBe('COMPLETED (dry run): 2 processed, 2 would change');
    expect(summaryLine({ ...summary, dryRun: false, writes: 3 })).toContain('Edits are in memory');
    expect(summaryLine({ ...summary, dryRun: false, writes: 3, saved: ['B.esp'] })).toContain('saved B.esp');
  });
});
