import type { ConflictMatrix, ScalarPresentation } from '../../core/backend';

export interface Field {
  path: string;
  base: string;
  index: number | null;
  value: string;
  editable: boolean;
  isRef: boolean;
  presentation?: ScalarPresentation;
}

export interface Snapshot {
  formKey: string;
  editorId: string;
  type: string;
  plugin: string;
  fields: Field[];
  counts: Map<string, number>;
}

export interface Section { id: string; title: string; hint?: string; match: (base: string) => boolean; custom?: boolean }
export interface FieldHint { list?: boolean; always?: boolean; readonly?: boolean; flags?: { bit: number; name: string }[]; options?: { value: string; name: string }[]; refTypes?: string; label?: string; note?: string; prose?: boolean; long?: boolean }
export type Hints = Record<string, FieldHint>;

export const OTHER_SECTION = 'other';
const INDEXED = /^(.*?)\[(\d+)\]$/;

export function snapshotOf(matrix: ConflictMatrix, plugin: string): Snapshot | null {
  const col = matrix.Plugins.indexOf(plugin);
  if (col < 0) return null;
  const prefix = `${matrix.Type}\\`;
  const fields: Field[] = [];
  const counts = new Map<string, number>();
  for (const row of matrix.Rows) {
    if (row.Group !== 'Semantic' || row.Field === 'SemanticUnavailable' ||
      (row.Statuses?.[col] === 'notdefined' && row.Editable?.[col] !== true)) continue;
    const stripped = row.Field.startsWith(prefix) ? row.Field.slice(prefix.length) : row.Field;
    if (stripped.endsWith('\\Count')) {
      counts.set(stripped.slice(0, -'\\Count'.length), Number(row.Values[col] ?? 0));
      continue;
    }
    const hit = INDEXED.exec(stripped);
    fields.push({
      path: row.Field,
      base: hit ? hit[1] : stripped,
      index: hit ? Number(hit[2]) : null,
      value: row.Values[col] ?? '',
      editable: row.Editable?.[col] === true,
      isRef: row.EditKind === 'Ref',
      presentation: row.Presentation,
    });
  }
  return { formKey: matrix.FormKey, editorId: matrix.EditorID, type: matrix.Type, plugin, fields, counts };
}

export const fieldOf = (snap: Snapshot, base: string, index: number | null = null) =>
  snap.fields.find(f => f.base === base && f.index === index);

export const listOf = (snap: Snapshot, base: string): Field[] =>
  snap.fields.filter(f => f.base === base && f.index !== null).sort((a, b) => a.index! - b.index!);

export const uniqueBases = (snap: Snapshot): string[] => [...new Set(snap.fields.map(f => f.base))];

export const prettyLabel = (base: string): string => {
  const spaced = base.replace(/([A-Z]+)([A-Z][a-z])/g, '$1 $2').replace(/([a-z0-9])([A-Z])/g, '$1 $2');
  return spaced.charAt(0).toUpperCase() + spaced.slice(1);
};

export const startsWith = (...prefixes: string[]) => (base: string) => prefixes.some(p => base.startsWith(p));
export const oneOf = (...names: string[]) => (base: string) => names.includes(base);
export const matching = (pattern: RegExp) => (base: string) => pattern.test(base);

export function placeFields(bases: string[], sections: Section[]): Map<string, string[]> {
  const placed = new Map<string, string[]>(sections.map(s => [s.id, []]));
  placed.set(OTHER_SECTION, []);
  for (const base of bases) {
    const section = sections.find(s => s.match(base));
    placed.get(section ? section.id : OTHER_SECTION)!.push(base);
  }
  return placed;
}

export interface Colour { prefix: string; r: string; g: string; b: string }

export function colourGroups(bases: string[]): Map<string, Colour> {
  const set = new Set(bases);
  const found = new Map<string, Colour>();
  for (const base of bases) {
    const prefix = base.endsWith('Red') ? base.slice(0, -3) : null;
    if (prefix && set.has(`${prefix}Green`) && set.has(`${prefix}Blue`)) {
      found.set(base, { prefix, r: base, g: `${prefix}Green`, b: `${prefix}Blue` });
    }
  }
  return found;
}

const hex2 = (n: number) => Math.max(0, Math.min(255, Math.round(n))).toString(16).padStart(2, '0');

export function toHex(r: string, g: string, b: string, scale: number): string {
  const channel = (v: string) => hex2((Number(v) || 0) * (255 / scale));
  return `#${channel(r)}${channel(g)}${channel(b)}`;
}

export function fromHex(hex: string, scale: number): [string, string, string] {
  const part = (i: number) => {
    const n = parseInt(hex.slice(1 + i * 2, 3 + i * 2), 16);
    return scale === 255 ? String(n) : String(Number((n * scale / 255).toFixed(4)));
  };
  return [part(0), part(1), part(2)];
}

export const colourScale = (type: string) => (type === 'IMGS' ? 1 : 255);

export const BOOL_OPTIONS = [{ value: '0', name: 'No' }, { value: '1', name: 'Yes' }];

export const OFFICIAL_MASTERS = /^(fallout4|dlcrobot|dlcworkshop0[123]|dlccoast|dlcnukaworld|dlcultrahighresolution)\.esm$/i;

export const isOfficialMaster = (plugin: string) => OFFICIAL_MASTERS.test(plugin);

export const isEmptyLinkValue = (value: string) => value === '' || value === 'NULL' || /^0+:/.test(value);

export const ownerOf = (formKey: string): string => formKey.slice(formKey.indexOf(':') + 1);

export const isHiddenBase = (base: string) => base.startsWith('Authoring\\');

export const visibleBases = (snap: Snapshot): string[] => uniqueBases(snap).filter(base => !isHiddenBase(base));

export const createdKey = (raw: unknown): string | undefined =>
  ((typeof raw === 'string' ? JSON.parse(raw) : raw) as { formKey?: string } | null)?.formKey;

export const labelFor = (base: string, hint?: FieldHint) => hint?.label ?? prettyLabel(base);

export const isProse = (base: string, hint?: FieldHint) => hint?.prose ?? base === 'Full';

export const LOCALIZED_VALUE = '<opaque/localized>';
