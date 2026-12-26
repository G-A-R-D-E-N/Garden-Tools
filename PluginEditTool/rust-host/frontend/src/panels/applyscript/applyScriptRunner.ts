import { errorText } from '../../core/errors';

type ArgKind = 's' | 'n' | 'b' | 'o' | 'n?' | 'b?';

export const CALL_ALLOWLIST: Readonly<Record<string, readonly ArgKind[]>> = {
  GetActivePlugins: [],
  GetPluginRecordTypes: ['s'],
  GetRecordsGrid: ['s', 's', 'n', 'n'],
  GetReferencedBy: ['s'],
  GetRecordPluginMatrix: ['s'],
  GetRecordTree: ['s', 's'],
  GetRecordDetails: ['s'],
  SearchRecords: ['s', 's', 's', 's', 's', 'n?'],
  ListMasters: ['s'],
  CheckEslEligibility: ['s'],
  GetFormListEntries: ['s', 's'],
  SetField: ['s', 's', 's', 's'],
  CopyAsOverride: ['s', 's', 's', 'b', 'b'],
  CopyAsOverrideMany: ['s', 's', 'b', 'b'],
  CopyAsNewRecord: ['s', 's', 's', 's'],
  CreateRecord: ['s', 's', 'o'],
  DeleteRecord: ['s', 's'],
  SetRecordName: ['s', 's', 's'],
  SetRecordFlags: ['s', 's', 'b?', 'b?', 'b?', 'b?'],
  AddListItem: ['s', 's', 's', 's'],
  RemoveListItem: ['s', 's', 's', 's'],
  InsertFormLinkListElement: ['s', 's', 's', 'n', 's'],
  RemoveFormLinkListElement: ['s', 's', 's', 'n'],
  AddFormListEntry: ['s', 's', 's', 'n?'],
  RemoveFormListEntry: ['s', 's', 'n'],
  AddMasters: ['s', 's'],
  CleanUnusedMasters: ['s', 'b'],
  CreatePlugin: ['s'],
};

export const WRITE_CALLS: Readonly<Record<string, number>> = {
  SetField: 0,
  CopyAsOverride: 2,
  CopyAsOverrideMany: 1,
  CopyAsNewRecord: 2,
  CreateRecord: 0,
  DeleteRecord: 0,
  SetRecordName: 0,
  SetRecordFlags: 0,
  AddListItem: 0,
  RemoveListItem: 0,
  InsertFormLinkListElement: 0,
  RemoveFormLinkListElement: 0,
  AddFormListEntry: 0,
  RemoveFormListEntry: 0,
  AddMasters: 0,
  CleanUnusedMasters: 0,
};

export const MAX_EXPORTS = 20;
export const MAX_EXPORT_CHARS = 10_000_000;

export const DEFAULT_MAX_WRITES = 1000;
export const MAX_WRITES_LIMIT = 1_000_000;
export const DEFAULT_TIMEOUT_SEC = 60;
export const MAX_TIMEOUT_SEC = 86400;
export const LOG_LINE_LIMIT = 2000;
export const SETTLE_GRACE_MS = 3000;

export function clampInt(value: number, min: number, max: number, fallback: number): number {
  if (!Number.isFinite(value)) return fallback;
  return Math.min(max, Math.max(min, Math.floor(value)));
}

export interface WorkerLike {
  postMessage(message: unknown): void;
  terminate(): void;
  onmessage: ((event: { data: unknown }) => void) | null;
  onerror: ((event: { message?: string }) => void) | null;
}

export interface LogLine { level: 'info' | 'log' | 'dry' | 'error'; text: string }

export interface RunOptions {
  code: string;
  plugins: readonly string[];
  signature: string;
  dryRun: boolean;
  maxWrites: number;
  timeoutMs: number;
  writable: (plugin: string) => boolean;
  exists?: (plugin: string) => boolean;
}

export interface ExportFile { name: string; mime: string; text: string }

export interface RunDeps {
  invoke: (method: string, args: unknown[]) => Promise<unknown>;
  onExport?: (file: ExportFile) => void;
  createWorker: (code: string) => WorkerLike;
  onLog: (line: LogLine) => void;
  onProgress?: (done: number, total: number) => void;
}

export type RunStatus = 'completed' | 'stopped' | 'timeout' | 'cap' | 'error';

export interface RunSummary {
  status: RunStatus;
  message: string;
  visited: number;
  changed: number;
  wouldChange: number;
  errors: number;
  dryRun: boolean;
}

export interface RunHandle { stop(): void; done: Promise<RunSummary> }

const isObject = (v: unknown): v is Record<string, unknown> => typeof v === 'object' && v !== null;

const isPlainObject = (v: unknown): v is Record<string, unknown> => isObject(v) && !Array.isArray(v);

function kindMatches(kind: ArgKind, value: unknown): boolean {
  switch (kind) {
    case 's': return typeof value === 'string';
    case 'b': return typeof value === 'boolean';
    case 'o': return isPlainObject(value);
    case 'b?': return value === null || typeof value === 'boolean';
    default: return typeof value === 'number' && Number.isFinite(value);
  }
}

function argsMatch(kinds: readonly ArgKind[], args: unknown[]): boolean {
  const required = kinds.filter(kind => !kind.endsWith('?')).length;
  if (args.length < required || args.length > kinds.length) return false;
  return args.every((value, i) => kindMatches(kinds[i], value));
}

export function normalizePluginName(name: string): string {
  return /\.(esp|esm|esl)$/i.test(name) ? name : name + '.esp';
}

function batchSize(itemsJson: string): number | undefined {
  try {
    const items: unknown = JSON.parse(itemsJson);
    return Array.isArray(items) && items.length > 0 ? items.length : undefined;
  } catch {
    return undefined;
  }
}

// Constraint: a batch that needs confirmation replies without an error and with `ok: 0`.
function copiedCount(reply: unknown): number {
  try {
    return Number((JSON.parse(String(reply)) as { ok?: unknown } | null)?.ok) || 0;
  } catch {
    return 0;
  }
}

// Constraint: a single copy the host refuses with EXISTS: or LOSES: writes nothing.
function changedCount(method: string, reply: unknown, weight: number): number {
  if (method === 'CopyAsOverrideMany') return copiedCount(reply);
  if (method === 'CopyAsOverride' && /^(EXISTS|LOSES):/.test(String(reply))) return 0;
  return weight;
}

// Constraint: the host reads only these payload keys; anything else would be silently dropped.
function unsupportedPayloadKey(signature: string, payload: Record<string, unknown>): string | undefined {
  const cell = signature.toUpperCase() === 'CELL';
  return Object.keys(payload).find(key => !(key === 'schema'
    || (key === 'editorId' && typeof payload.editorId === 'string')
    || (cell && (key === 'worldspace' || key === 'x' || key === 'y'))));
}

export function startRun(options: RunOptions, deps: RunDeps): RunHandle {
  const maxWrites = clampInt(options.maxWrites, 1, MAX_WRITES_LIMIT, DEFAULT_MAX_WRITES);
  const timeoutSec = clampInt(options.timeoutMs / 1000, 1, MAX_TIMEOUT_SEC, DEFAULT_TIMEOUT_SEC);
  const selected = new Set(options.plugins.map(name => name.toLowerCase()));
  const log = (level: LogLine['level'], text: string) =>
    deps.onLog({ level, text: text.length > LOG_LINE_LIMIT ? text.slice(0, LOG_LINE_LIMIT) + '... (truncated)' : text });
  const summary: RunSummary = {
    status: 'completed', message: '', visited: 0, changed: 0, wouldChange: 0, errors: 0, dryRun: options.dryRun,
  };
  const inflight = new Set<Promise<unknown>>();
  let finished = false;
  let writeAttempts = 0;
  let exported = 0;
  const created = new Set<string>();
  let resolveDone: (s: RunSummary) => void = () => undefined;
  const done = new Promise<RunSummary>(resolve => { resolveDone = resolve; });

  let worker: WorkerLike;
  try {
    worker = deps.createWorker(options.code);
  } catch (e) {
    summary.status = 'error';
    summary.errors = 1;
    summary.message = 'Could not start the script worker: ' + errorText(e);
    log('error', summary.message);
    return { stop: () => undefined, done: Promise.resolve(summary) };
  }

  const finish = (status: RunStatus, message: string) => {
    if (finished) return;
    finished = true;
    clearTimeout(timer);
    worker.onmessage = null;
    worker.onerror = null;
    worker.terminate();
    summary.status = status;
    summary.message = message;
    let graceTimer: ReturnType<typeof setTimeout> | undefined;
    const grace = new Promise<void>(resolve => { graceTimer = setTimeout(resolve, SETTLE_GRACE_MS); });
    void Promise.race([Promise.allSettled([...inflight]), grace]).then(() => {
      clearTimeout(graceTimer);
      resolveDone(summary);
    });
  };

  const reply = (message: unknown) => { if (!finished) worker.postMessage(message); };
  const fail = (id: number, message: string) => {
    summary.errors++;
    log('error', message);
    reply({ t: 'fail', id, message });
  };

  const handleCall = (id: number, method: string, args: unknown[]) => {
    const kinds = Object.hasOwn(CALL_ALLOWLIST, method) ? CALL_ALLOWLIST[method] : undefined;
    if (!kinds) return fail(id, `Call not allowed in Apply Script: ${method}`);
    if (!argsMatch(kinds, args)) return fail(id, `Invalid arguments for ${method}`);
    if (method === 'CreateRecord') {
      const key = unsupportedPayloadKey(args[1] as string, args[2] as Record<string, unknown>);
      if (key !== undefined) return fail(id, `CreateRecord payload field ${key} has no host operation`);
    }

    let write = false;
    let target = '';
    let weight = 1;
    if (method === 'CreatePlugin') {
      write = true;
      target = normalizePluginName(String(args[0]).trim());
      if (target === '.esp') return fail(id, `Invalid arguments for ${method}`);
    } else if (Object.hasOwn(WRITE_CALLS, method) && !(method === 'CleanUnusedMasters' && args[1] !== true)) {
      write = true;
      target = args[WRITE_CALLS[method]] as string;
      if (method === 'CopyAsOverrideMany') {
        const count = batchSize(args[0] as string);
        if (count === undefined) return fail(id, `Invalid arguments for ${method}`);
        weight = count;
      }
    }
    if (write) {
      const what = method === 'SetField' ? `${args[1]} ${args[2]}` : `${method} ${typeof args[1] === 'string' ? args[1] : ''}`.trim();
      const makes = created.has(target.toLowerCase());
      if (method !== 'CreatePlugin') {
        if (!selected.has(target.toLowerCase()) && !makes) {
          return fail(id, `Write refused: ${target} was not selected for this run (${what})`);
        }
        if (!makes && !options.writable(target)) {
          return fail(id, `Write refused: ${target} is read-only (${what})`);
        }
      }
      if (writeAttempts + weight > maxWrites) {
        log('error', `Write cap of ${maxWrites} reached`);
        return finish('cap', `Stopped: write cap of ${maxWrites} reached`);
      }
      writeAttempts += weight;
      if (options.dryRun) {
        summary.wouldChange += weight;
        if (method === 'CreatePlugin' && !options.exists?.(target)) created.add(target.toLowerCase());
        log('dry', method === 'SetField'
          ? `[dry run] would set ${target} ${args[1]} ${args[2]} = ${JSON.stringify(args[3])}`
          : `[dry run] would ${method} ${JSON.stringify(args)}`);
        return reply({ t: 'result', id, value: 'dry-run' });
      }
    }

    const call = (async () => {
      try {
        const value = await deps.invoke(method, args);
        if (write) summary.changed += changedCount(method, value, weight);
        // Constraint: an existing plugin that was only opened stays outside the run's write set.
        if (method === 'CreatePlugin' && String(value).startsWith('Created ')) created.add(target.toLowerCase());
        reply({ t: 'result', id, value });
      } catch (e) {
        fail(id, `${method} failed: ${errorText(e)}`);
      }
    })();
    inflight.add(call);
    void call.finally(() => inflight.delete(call));
  };

  worker.onmessage = event => {
    if (finished) return;
    const m = event.data;
    if (!isObject(m)) return;
    switch (m.t) {
      case 'call':
        if (typeof m.id === 'number' && typeof m.method === 'string' && Array.isArray(m.args)) {
          handleCall(m.id, m.method, m.args);
        }
        return;
      case 'log':
        if (typeof m.text === 'string') log('log', m.text);
        return;
      case 'export':
        if (typeof m.name === 'string' && typeof m.text === 'string' && typeof m.mime === 'string') {
          if (exported >= MAX_EXPORTS || m.text.length > MAX_EXPORT_CHARS) {
            log('error', `Export refused: ${m.name} (limit ${MAX_EXPORTS} files of ${MAX_EXPORT_CHARS} characters)`);
          } else {
            exported++;
            deps.onExport?.({ name: m.name, mime: m.mime, text: m.text });
            log('info', `Export ready: ${m.name}`);
          }
        }
        return;
      case 'visit':
        if (typeof m.n === 'number' && Number.isInteger(m.n) && m.n > 0) summary.visited += m.n;
        return;
      case 'progress':
        if (Number.isFinite(m.done) && Number.isFinite(m.total)) deps.onProgress?.(Number(m.done), Number(m.total));
        return;
      case 'done':
        return finish('completed', 'Script finished');
      case 'error': {
        const text = typeof m.message === 'string' ? m.message : 'Script failed';
        summary.errors++;
        log('error', `Script error: ${text}`);
        return finish('error', text);
      }
    }
  };
  worker.onerror = event => {
    const text = event.message || 'Script worker crashed';
    summary.errors++;
    log('error', `Script error: ${text}`);
    finish('error', text);
  };

  const timer = setTimeout(() => {
    log('error', `Timed out after ${timeoutSec} s`);
    finish('timeout', `Stopped: timed out after ${timeoutSec} s`);
  }, timeoutSec * 1000);

  worker.postMessage({
    t: 'run',
    ctx: { plugins: [...options.plugins], signature: options.signature, dryRun: options.dryRun },
  });

  return { stop: () => finish('stopped', 'Stopped by user'), done };
}
