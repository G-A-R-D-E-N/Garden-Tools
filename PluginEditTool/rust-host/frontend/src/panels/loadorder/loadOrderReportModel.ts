export type ReportSeverity = 'error' | 'warning' | 'info';

export interface LoadOrderReportRow {
  severity: ReportSeverity;
  code: string;
  plugin: string;
  message: string;
  count: number;
  examples: string[];
}

export interface LoadOrderNumbers {
  fullPlugins: number;
  lightPlugins: number;
  ba2Archives: number;
}

export interface LoadOrderReport {
  counts: LoadOrderNumbers;
  limits: LoadOrderNumbers;
  errors: number;
  warnings: number;
  infos: number;
  skippedArchives: number;
  truncated: boolean;
  rows: LoadOrderReportRow[];
}

export type MeterState = 'unset' | 'ok' | 'full' | 'over';

export const DEFAULT_LIMITS: LoadOrderNumbers = { fullPlugins: 254, lightPlugins: 4096, ba2Archives: 0 };

export const DEFAULT_CHECKS = { models: 500, textures: 500 };

const SEVERITIES: readonly ReportSeverity[] = ['error', 'warning', 'info'];

function numbers(raw: unknown, what: string): LoadOrderNumbers {
  const value = raw as Partial<Record<keyof LoadOrderNumbers, unknown>> | null;
  const read = (key: keyof LoadOrderNumbers): number => {
    const found = value?.[key];
    if (typeof found !== 'number' || !Number.isFinite(found)) throw new Error(`load order report: ${what}.${key} is missing`);
    return found;
  };
  return { fullPlugins: read('fullPlugins'), lightPlugins: read('lightPlugins'), ba2Archives: read('ba2Archives') };
}

export function parseLoadOrderReport(text: string): LoadOrderReport {
  const raw = JSON.parse(text) as Record<string, unknown>;
  if (!raw || !Array.isArray(raw.rows)) throw new Error('load order report: no rows in the reply');
  const rows = raw.rows.map((row: Record<string, unknown>): LoadOrderReportRow => {
    const severity = SEVERITIES.find(name => name === row.severity);
    if (!severity) throw new Error(`load order report: unknown severity ${String(row.severity)}`);
    return {
      severity,
      code: String(row.code ?? ''),
      plugin: String(row.plugin ?? ''),
      message: String(row.message ?? ''),
      count: typeof row.count === 'number' ? row.count : 1,
      examples: Array.isArray(row.examples) ? row.examples.map(String) : [],
    };
  });
  const count = (key: string) => (typeof raw[key] === 'number' ? (raw[key] as number) : 0);
  return {
    counts: numbers(raw.counts, 'counts'),
    limits: numbers(raw.limits, 'limits'),
    errors: count('errors'),
    warnings: count('warnings'),
    infos: count('infos'),
    skippedArchives: count('skippedArchives'),
    truncated: raw.truncated === true,
    rows,
  };
}

export function meterState(used: number, limit: number): MeterState {
  if (limit <= 0) return 'unset';
  if (used > limit) return 'over';
  return used === limit ? 'full' : 'ok';
}

export function meterPercent(used: number, limit: number): number {
  return limit <= 0 ? 0 : Math.min(100, Math.round((used / limit) * 100));
}

export function limitFromText(text: string, fallback: number): number {
  const value = Number.parseInt(text, 10);
  return Number.isFinite(value) && value >= 0 ? value : fallback;
}

export function rowMatches(row: LoadOrderReportRow, filter: string): boolean {
  const needle = filter.trim().toLowerCase();
  if (needle === '') return true;
  return [row.plugin, row.code, row.message, ...row.examples].some(part => part.toLowerCase().includes(needle));
}
