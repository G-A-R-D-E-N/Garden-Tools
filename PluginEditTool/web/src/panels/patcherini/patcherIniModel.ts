import type { PatcherDiagnostic, PatcherFormat, PatcherSeverity } from '../../core/backend';

export const FORMATS: readonly { id: PatcherFormat; label: string; fileHint: string }[] = [
  { id: 'robco', label: 'RobCo Patcher', fileHint: 'MyMod.ini' },
  { id: 'spid', label: 'Spell Perk Item Distributor', fileHint: 'MyMod_DISTR.ini' },
  { id: 'bos', label: 'Base Object Swapper', fileHint: 'MyMod_SWAP.ini' },
];

export const ROBCO_KEYS = ['filterByRaces', 'filterByKeywords', 'changeAVIFS', 'spellsToAdd', 'filterByWeapons', 'setNewAmmo'];
export const SPID_TYPES = ['Spell', 'LevSpell', 'Perk', 'Item', 'DeathItem', 'Package', 'Keyword', 'Outfit', 'SleepOutfit', 'Faction', 'Skin', 'Form'];
export const BOS_SECTIONS = ['Forms', 'References', 'Transforms', 'Properties'];

export interface FieldSpec {
  name: string;
  label: string;
  options?: readonly string[];
  placeholder?: string;
}

export const ADD_FIELDS: Record<'spid' | 'bos', readonly FieldSpec[]> = {
  spid: [
    { name: 'type', label: 'Type', options: SPID_TYPES },
    { name: 'form', label: 'Form', placeholder: 'EditorID or 0x800~Plugin.esp' },
    { name: 'strings', label: 'Strings', placeholder: 'NONE' },
    { name: 'forms', label: 'Filter forms', placeholder: 'NONE' },
    { name: 'level', label: 'Level', placeholder: '25/50 or Strength(10/50)' },
    { name: 'traits', label: 'Traits', placeholder: 'F/-U' },
    { name: 'count', label: 'Count or index', placeholder: '1-3' },
    { name: 'chance', label: 'Chance', placeholder: '100' },
  ],
  bos: [
    { name: 'section', label: 'Section', options: BOS_SECTIONS },
    { name: 'original', label: 'Original', placeholder: 'EditorID or 0x800~Plugin.esp' },
    { name: 'swaps', label: 'Swap with', placeholder: 'EditorID or 0x800~Plugin.esp' },
    { name: 'transforms', label: 'Transforms', placeholder: 'pos(0,0,10)' },
    { name: 'chance', label: 'Chance', placeholder: 'chance(50)' },
    { name: 'filters', label: 'Filters', placeholder: 'only for [Forms|filters]' },
  ],
};

export function isPatcherFormat(value: unknown): value is PatcherFormat {
  return value === 'robco' || value === 'spid' || value === 'bos';
}

function utf8Length(codePoint: number): number {
  if (codePoint < 0x80) return 1;
  if (codePoint < 0x800) return 2;
  return codePoint < 0x10000 ? 3 : 4;
}

export function utf8ToUtf16Column(lineText: string, byteOffset: number): number {
  let bytes = 0;
  let column = 0;
  for (const ch of lineText) {
    if (bytes >= byteOffset) break;
    bytes += utf8Length(ch.codePointAt(0) ?? 0);
    column += ch.length;
  }
  return column;
}

export function splitEditorLines(text: string): string[] {
  return text.split('\n');
}

export interface LineEndings { byLine: Map<string, string[]>; fallback: string }

export function splitLineEndings(text: string): { text: string; endings: LineEndings } {
  const byLine = new Map<string, string[]>();
  let crlf = 0;
  for (const match of text.matchAll(/([^\n]*?)(\r?\n)/g)) {
    const [, line, ending] = match;
    if (ending === '\r\n') crlf += 1;
    byLine.set(line, [...(byLine.get(line) ?? []), ending]);
  }
  const lf = text.replace(/\r\n/g, '\n');
  return { text: lf, endings: { byLine, fallback: crlf * 2 > lf.split('\n').length - 1 ? '\r\n' : '\n' } };
}

export function restoreLineEndings(text: string, endings: LineEndings): string {
  const queues = new Map([...endings.byLine].map(([line, list]) => [line, [...list]]));
  const lines = text.split('\n');
  return lines.map((line, i) => i === lines.length - 1 ? line : line + (queues.get(line)?.shift() ?? endings.fallback)).join('');
}

export function lineStarts(text: string): number[] {
  const starts: number[] = [];
  const bom = text.startsWith('\uFEFF') ? 1 : 0;
  let offset = 0;
  for (const line of splitEditorLines(text)) {
    starts.push(starts.length === 0 ? bom : offset);
    offset += line.length + 1;
  }
  return starts;
}

export function diagnosticRange(text: string, diagnostic: PatcherDiagnostic): { from: number; to: number } {
  const lines = splitEditorLines(text);
  const index = Math.min(Math.max(diagnostic.Line - 1, 0), lines.length - 1);
  const start = lineStarts(text)[index] ?? 0;
  const raw = lines[index] ?? '';
  const content = (index === 0 ? raw.replace(/^\uFEFF/, '') : raw).replace(/\r$/, '');
  const from = utf8ToUtf16Column(content, diagnostic.Start);
  const to = Math.max(from, utf8ToUtf16Column(content, diagnostic.End));
  return { from: start + from, to: start + to };
}

const RANK: Record<PatcherSeverity, number> = { error: 3, warning: 2, info: 1 };

export function worstSeverityByLine(diagnostics: readonly PatcherDiagnostic[]): Map<number, PatcherSeverity> {
  const worst = new Map<number, PatcherSeverity>();
  for (const row of diagnostics) {
    const current = worst.get(row.Line);
    if (!current || RANK[row.Severity] > RANK[current]) worst.set(row.Line, row.Severity);
  }
  return worst;
}

export interface LookupHit {
  FormKey: string;
  EditorID: string;
  Plugin?: string;
}

export function formReference(format: PatcherFormat, hit: LookupHit): string {
  const separator = hit.FormKey.indexOf(':');
  const localId = (separator < 0 ? hit.FormKey : hit.FormKey.slice(0, separator)).replace(/^0x/i, '').toUpperCase();
  const plugin = (separator < 0 ? '' : hit.FormKey.slice(separator + 1)) || hit.Plugin || '';
  if (format === 'robco') return `${plugin}|${localId}`;
  if (hit.EditorID) return hit.EditorID;
  const trimmed = localId.replace(/^0+(?=.)/, '');
  return `0x${trimmed}~${plugin}`;
}

export function insertAt(text: string, caret: number, snippet: string): { text: string; caret: number } {
  const at = Math.min(Math.max(caret, 0), text.length);
  return { text: text.slice(0, at) + snippet + text.slice(at), caret: at + snippet.length };
}

export function addEntryFields(
  format: PatcherFormat,
  values: Record<string, string>,
  robcoRows: readonly { key: string; value: string }[],
): [string, string][] {
  if (format === 'robco') {
    return robcoRows.filter(row => row.key.trim() !== '').map(row => [row.key, row.value]);
  }
  return ADD_FIELDS[format].map(spec => [spec.name, values[spec.name] ?? spec.options?.[0] ?? ''] as [string, string]);
}

export function suggestedPath(format: PatcherFormat, currentPath: string): string {
  if (currentPath) return currentPath;
  return FORMATS.find(f => f.id === format)?.fileHint ?? 'MyMod.ini';
}
