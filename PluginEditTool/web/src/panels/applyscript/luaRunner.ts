import type { ScriptHost } from '../../core/hosts/script';

export interface LuaRunOptions {
  source: string;
  name: string;
  sourcePlugin: string;
  targetPlugin: string;
  signatures: string[];
  formKeys: string[];
  dryRun: boolean;
  save: boolean;
  maxWrites: number;
  timeLimitSeconds: number;
}

export interface LuaSummary {
  status: string;
  error: string;
  processed: number;
  writes: number;
  wouldChange: number;
  dryRun: boolean;
  saved: string[];
}

export interface LuaRunHandle {
  stop: () => void;
  done: Promise<LuaSummary>;
}

export interface LuaCallbacks {
  onLog: (lines: string[]) => void;
  onProgress: (done: number, total: number) => void;
}

interface PollReply {
  running?: boolean;
  cursor?: number;
  lines?: string[];
  progress?: { done?: number; total?: number };
  summary?: LuaSummary;
}

export const asJson = <T,>(value: unknown): T => (typeof value === 'string' ? JSON.parse(value) : value) as T;

const failed = (error: string): LuaSummary => ({
  status: 'failed', error, processed: 0, writes: 0, wouldChange: 0, dryRun: false, saved: [],
});

export function startLuaRun(host: ScriptHost, options: LuaRunOptions, callbacks: LuaCallbacks, intervalMs = 250): LuaRunHandle {
  let runId = '';
  let stopRequested = false;
  const stop = () => {
    stopRequested = true;
    if (runId) void host.Stop(runId).catch(() => undefined);
  };
  const done = (async (): Promise<LuaSummary> => {
    try {
      runId = asJson<{ runId: string }>(await host.Start({ ...options })).runId;
      if (stopRequested) await host.Stop(runId).catch(() => undefined);
      let cursor = 0;
      for (;;) {
        const reply = asJson<PollReply>(await host.Poll(runId, cursor));
        cursor = reply.cursor ?? cursor;
        if (reply.lines?.length) callbacks.onLog(reply.lines);
        if (reply.progress) callbacks.onProgress(reply.progress.done ?? 0, reply.progress.total ?? 0);
        if (!reply.running) return reply.summary ?? failed('The run ended without a summary');
        await new Promise(resolve => setTimeout(resolve, intervalMs));
      }
    } catch (e) {
      if (runId) await host.Stop(runId).catch(() => undefined);
      return failed(e instanceof Error ? e.message : String(e));
    }
  })();
  return { stop, done };
}

export function summaryLine(s: LuaSummary): string {
  const changes = s.dryRun ? `${s.wouldChange} would change` : `${s.writes} changed`;
  const saved = s.saved.length > 0 ? `, saved ${s.saved.join(', ')}` : '';
  const edits = !s.dryRun && s.writes > 0 && s.saved.length === 0 ? '. Edits are in memory; save the plugin to write them.' : '';
  return `${s.status.toUpperCase()}${s.dryRun ? ' (dry run)' : ''}: ${s.processed} processed, ${changes}${saved}`
    + (s.error ? ` - ${s.error}` : '') + edits;
}
