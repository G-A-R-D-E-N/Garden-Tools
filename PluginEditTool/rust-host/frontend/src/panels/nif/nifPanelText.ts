import type { VerifyCheck } from '../../nifmodes/Issues';

export const baseName = (p: string) => p.replace(/[\\/]+$/, '').split(/[\\/]/).pop() || p;

export const errorText = (e: unknown) => e instanceof Error ? e.message : String(e);

export function parseVerify(raw: string): { text: string; checks: VerifyCheck[] | null } | null {
  try {
    const parsed = JSON.parse(raw) as { text?: unknown; checks?: unknown };
    return typeof parsed.text === 'string'
      ? { text: parsed.text, checks: Array.isArray(parsed.checks) ? parsed.checks as VerifyCheck[] : null }
      : null;
  } catch {
    return null;
  }
}

export function makeBanner(text: string): { kind: 'ok' | 'warn' | 'error'; text: string } {
  const result = text.split('\n').find(l => l.startsWith('RESULT:'));
  if (result) {
    const failedMatch = result.match(/(\d+)\s+failed/);
    const failed = failedMatch ? failedMatch[1] : null;
    if (failed !== null) return { kind: failed !== '0' ? 'warn' : 'ok', text: result.replace('RESULT:', '').trim() };
    if (/FAILED/i.test(result)) return { kind: 'error', text: result.replace('RESULT:', '').trim() };
    return { kind: 'ok', text: result.replace('RESULT:', '').trim() };
  }
  if (/^\s*\{/.test(text)) return { kind: 'ok', text: 'Inspected -- JSON below' };
  if (/error|cannot|not found|FAILED/i.test(text)) return { kind: 'error', text: 'Failed -- see output' };
  return { kind: 'ok', text: 'Done' };
}
