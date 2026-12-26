export type LogSeverity = 'error' | 'warn' | 'ok';

const WARN_PATTERN = /missing|not found|unavailable|skipped|cancelled|ignored|chosen|[1-9]\d* failed/i;
const BLOCKED_PREFIX = /(^|\] )x /;

export function logSeverity(line: string): LogSeverity {
  if (line.includes('✗')) return 'error';
  if (line.includes('ℹ')) return 'ok';
  if (line.includes('⚠') || BLOCKED_PREFIX.test(line) || WARN_PATTERN.test(line)) return 'warn';
  return 'ok';
}

const RANK: Record<LogSeverity, number> = { ok: 0, warn: 1, error: 2 };

export function raiseSeverity(current: LogSeverity | null, next: LogSeverity): LogSeverity | null {
  if (next === 'ok') return current;
  return current !== null && RANK[current] >= RANK[next] ? current : next;
}

export interface CellBatchTimings {
  meshes?: number;
  errors?: number;
  wallMs?: number;
  threadSumMs?: number;
  indexMs?: number;
  resolveMs?: number;
  extractMs?: number;
  convertMs?: number;
  slowestMs?: number;
  slowestPath?: string;
  dumpMs?: number;
  jsonBytes?: number;
}

export interface CellTextureTimings {
  textureCalls?: number;
  decodeMs?: number;
  pngWriteMs?: number;
  base64Ms?: number;
}

const seconds = (ms: number | undefined): string => `${((ms ?? 0) / 1000).toFixed(2)}s`;

export function formatCellTimings(
  batch: CellBatchTimings | null | undefined,
  textures?: CellTextureTimings | null,
): string {
  const b = batch ?? {};
  const meshes = `meshes ${seconds(b.wallMs)} (resolve ${seconds(b.resolveMs)}/extract ${seconds(b.extractMs)}/convert ${seconds(b.convertMs)})`;
  const texture = textures
    ? `textures ${textures.textureCalls ?? 0} calls ${seconds((textures.decodeMs ?? 0) + (textures.pngWriteMs ?? 0) + (textures.base64Ms ?? 0))}`
    : 'textures -';
  return `Timing: index ${seconds(b.indexMs)}, ${meshes}, ${texture}`;
}
