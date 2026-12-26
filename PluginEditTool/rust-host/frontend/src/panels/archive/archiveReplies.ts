import type { ArchiveEntry } from '../../core/backend';
import { errorText } from '../../core/errors';

export function parseArchiveReply<T>(raw: unknown): T {
  let value: unknown = raw;
  for (let i = 0; i < 3 && typeof value === 'string'; i++) {
    const trimmed = value.trim();
    if (!trimmed || (trimmed[0] !== '{' && trimmed[0] !== '[' && trimmed[0] !== '"')) break;
    try { value = JSON.parse(trimmed); } catch { break; }
  }
  return value as T;
}

const existsFailure = (error: unknown) =>
  /ArchiveOutputExists|OutputExists|EXISTS:|already exists/i.test(errorText(error));

/** Returns `null` when the user declines to replace an existing output. */
export async function withOverwriteConfirm(
  attempt: (overwrite: boolean) => Promise<unknown>,
  confirmReplace: () => Promise<boolean>,
): Promise<unknown> {
  let res: unknown;
  try {
    res = await attempt(false);
  } catch (e) {
    if (!existsFailure(e)) throw e;
    res = `EXISTS: ${errorText(e)}`;
  }
  if (typeof res === 'string' && res.startsWith('EXISTS:')) {
    if (!await confirmReplace()) return null;
    res = await attempt(true);
  }
  return res;
}

export function packReplyText(reply: unknown, output: string, failure = 'pack failed'): string {
  if (typeof reply === 'string' && !/^\s*\{/.test(reply)) return reply;
  const parsed = parseArchiveReply<{ ok?: boolean; error?: string; fileCount?: number; editCount?: number; parts?: { path?: string }[] }>(reply);
  if (!parsed || typeof parsed !== 'object') return typeof reply === 'string' ? reply : String(reply ?? '');
  if (parsed.error || parsed.ok === false) return 'Error: ' + (parsed.error ?? failure);
  const count = parsed.editCount ?? parsed.fileCount ?? 0;
  const dest = parsed.parts?.[0]?.path ?? output;
  return `Packed ${count} file(s) into ${dest} (native Radicle BA2).`;
}

interface ExtractReply {
  ok?: boolean; error?: string; outputDir?: string; extractedCount?: number;
  skippedExisting?: number; missing?: string[]; truncated?: boolean;
}

function extractSummary(parsed: ExtractReply, fallbackDir: string) {
  const dir = parsed.outputDir || fallbackDir;
  const count = parsed.extractedCount ?? 0;
  const skipped = parsed.skippedExisting ?? 0;
  const missing = parsed.missing?.length ?? 0;
  const notes = [
    skipped > 0 ? `${skipped} existing file(s) skipped` : '',
    missing > 0 ? `${missing} not found` : '',
    parsed.truncated ? 'more files matched than the limit' : '',
  ].filter(Boolean);
  return {
    text: `Extracted ${count} file(s) to ${dir}${notes.length ? ` (${notes.join(', ')})` : ''}`,
    ok: count > 0 || skipped > 0,
    outDir: dir,
  };
}

export function extractReplyText(reply: unknown, fallbackDir: string): { text: string; ok: boolean; outDir: string } {
  if (typeof reply === 'string' && !/^\s*\{/.test(reply)) {
    const ok = /^Extracted/.test(reply);
    return { text: reply, ok, outDir: ok ? fallbackDir : '' };
  }
  const parsed = parseArchiveReply<ExtractReply>(reply);
  if (!parsed || typeof parsed !== 'object') return { text: String(reply ?? ''), ok: false, outDir: '' };
  if (parsed.error || parsed.ok === false) return { text: 'Error: ' + (parsed.error ?? 'extract failed'), ok: false, outDir: '' };
  return extractSummary(parsed, fallbackDir);
}

export function parseListing(raw: unknown) {
  const parsed = parseArchiveReply<{ archiveName?: string; totalCount?: number; shownCount?: number; truncated?: boolean; entries?: ArchiveEntry[]; error?: string }>(raw);
  if (parsed.error) throw new Error(parsed.error);
  if (!parsed.entries) throw new Error('no entries');
  return {
    entries: parsed.entries,
    meta: {
      totalCount: parsed.totalCount ?? parsed.entries.length,
      shownCount: parsed.shownCount ?? parsed.entries.length,
      truncated: !!parsed.truncated,
    },
  };
}
