import type { ConflictFieldRow } from '../../core/backend';
import { rawEditable } from './scalarPresentation';
import { SEV_ORDER } from './recordStatus';

const SIGNATURE_PREFIX = /^[A-Z0-9_]{4}\\/;
const ALIASES: Record<string, string> = { Full: 'Full Name', EDID: 'Editor ID', EditorID: 'Editor ID' };

const spaced = (word: string) =>
  ALIASES[word] ?? word.replace(/([a-z0-9])([A-Z])/g, '$1 $2').replace(/([A-Z]+)([A-Z][a-z])/g, '$1 $2');

export const stripPrefix = (path: string) => path.replace(SIGNATURE_PREFIX, '');

export function prettyLabel(label: string): string {
  return stripPrefix(label).split('\\').map(segment => {
    const at = segment.indexOf('[');
    return at < 0 ? spaced(segment) : spaced(segment.slice(0, at)) + segment.slice(at);
  }).join(' / ');
}

export const isAuthoring = (r: ConflictFieldRow) => r.Field.startsWith('Authoring\\');

export const isEmptyValue = (v: string | undefined) => {
  const t = (v ?? '').trim();
  return t === '' || /^[-+]?0+(\.0*)?$/.test(t) || /^none$/i.test(t);
};

export const isRowEmpty = (r: ConflictFieldRow) => r.Values.every(isEmptyValue);

export function isGenuineConflict(r: ConflictFieldRow) {
  if (!r.Differs || r.HasChildren) return false;
  const nonEmpty = r.Values.filter(v => v !== '' && v != null);
  return nonEmpty.length >= 2 && !nonEmpty.every(v => v === nonEmpty[0]);
}

const isBlank = (r: ConflictFieldRow, v: string | undefined) =>
  v === undefined || v === '' || (r.Presentation?.kind !== 'flags' && /^none$/i.test(v));

export interface BlankOverride { col: number; value: string }

export function blankOverride(r: ConflictFieldRow, winnerIdx: number): BlankOverride | null {
  if (r.HasChildren || r.Group === 'Raw' || isAuthoring(r) || winnerIdx <= 0) return null;
  if (!isBlank(r, r.Values[winnerIdx])) return null;
  for (let i = winnerIdx - 1; i >= 0; i--) {
    const v = r.Values[i];
    if (isBlank(r, v)) continue;
    return v.startsWith('<opaque') ? null : { col: i, value: v };
  }
  return null;
}

export function winnerIndex(plugins: string[], winner: string) {
  const i = plugins.lastIndexOf(winner);
  return i >= 0 ? i : plugins.length - 1;
}

interface SectionDef { id: string; label: string; test: RegExp }
const SECTION_DEFS: SectionDef[] = [
  { id: 'templates', label: 'Object Templates', test: /^ObjectTemplate/ },
  { id: 'attacks', label: 'Attacks', test: /^Attack/ },
  { id: 'destruction', label: 'Destruction Data', test: /^Destruction/ },
  { id: 'sounds', label: 'Actor Sounds', test: /Sound/ },
  { id: 'keywords', label: 'Keywords & Factions', test: /Keyword|Faction/ },
  { id: 'ai', label: 'AI Data', test: /^AI|Package|CombatStyle/ },
  { id: 'visuals', label: 'Models & Visuals', test: /Model|Texture|Icon|Morph|Hair|HeadPart|Face|Tint|Material|Color|Bound|Height|Skin/ },
  { id: 'stats', label: 'Stats & Leveling', test: /Level|Health|ActionPoints|Calc|Value|Weight|Damage|Rating|Speed|Skill|Disposition|Stat/ },
  { id: 'identity', label: 'Identity & Flags', test: /^(Full|EDID|EditorID|Name|ShortName|Description)$|Flags/ },
];
const LINKS = { id: 'links', label: 'FormLinks & References' };
const OTHER = { id: 'other', label: 'Other' };
export const SECTION_ORDER = [
  'identity', 'stats', 'ai', 'attacks', 'destruction', 'sounds', 'keywords', 'visuals', 'templates', 'links', 'other',
];

export function sectionOf(r: ConflictFieldRow): { id: string; label: string } {
  const head = stripPrefix(r.Field).split('\\')[0].replace(/\[.*$/, '');
  return SECTION_DEFS.find(d => d.test.test(head)) ?? (r.Kind === 'FormID' ? LINKS : OTHER);
}

export interface Section {
  id: string; label: string; rows: ConflictFieldRow[];
  conflicts: number; empty: number; allEmpty: boolean;
}

export function buildSections(rows: ConflictFieldRow[]): Section[] {
  const byId = new Map<string, Section>();
  for (const r of rows) {
    if (isAuthoring(r)) continue;
    const def = sectionOf(r);
    let s = byId.get(def.id);
    if (!s) byId.set(def.id, s = { ...def, rows: [], conflicts: 0, empty: 0, allEmpty: true });
    s.rows.push(r);
    if (isGenuineConflict(r)) s.conflicts++;
    if (isRowEmpty(r)) s.empty++; else s.allEmpty = false;
  }
  return SECTION_ORDER.flatMap(id => byId.get(id) ?? []);
}

export const pluginWritable = (rows: ConflictFieldRow[], col: number) =>
  !rows.some(r => r.Editable) || rows.some(r => r.Editable?.[col] === true);

export type ReadOnlyKind = 'structural' | 'localized' | 'opaque' | 'count' | 'plugin' | 'refused';

export function readOnlyReason(r: ConflictFieldRow, col: number, plugin: string, writable: boolean):
  { kind: ReadOnlyKind; text: string } | null {
  const v = r.Values[col] ?? '';
  if (r.Group === 'Raw' || isAuthoring(r)) {
    return { kind: 'structural', text: 'Structural data: shown for inspection only. Edit the decoded field instead.' };
  }
  if (v === '<opaque/localized>') {
    return { kind: 'localized', text: 'Localized string: the text lives in the plugin string tables, so it cannot be edited inline.' };
  }
  if (v.startsWith('<opaque') || (r.Presentation && v !== '' && !rawEditable(v, r.Presentation))) {
    return { kind: 'opaque', text: 'Opaque value: it could not be decoded into an editable form. Inspect it in Raw / Advanced.' };
  }
  if (r.Field.endsWith('\\Count')) {
    return { kind: 'count', text: 'Derived count: it follows the number of list entries and changes when entries are added or removed.' };
  }
  if (!writable) {
    return { kind: 'plugin', text: `${plugin} is read-only (official master or Data folder plugin). Copy the record as an override into a patch to change it.` };
  }
  if (r.Editable?.[col] === false && v !== '') {
    return { kind: 'refused', text: 'This value has no inline editor.' };
  }
  return null;
}

export interface ConflictGroup { label: string; rows: ConflictFieldRow[]; severity: string; conflicts: number }

export function conflictGroupsOf(rows: ConflictFieldRow[]): ConflictGroup[] {
  const groups: ConflictGroup[] = [];
  let cur: ConflictGroup | null = null;
  for (const r of rows) {
    if (r.HasChildren && r.Level <= 1) {
      if (cur && cur.rows.length > 0) groups.push(cur);
      cur = { label: r.DisplayLabel || r.Field, rows: [], severity: 'none', conflicts: 0 };
    } else if (isGenuineConflict(r)) {
      if (!cur) cur = { label: 'General', rows: [], severity: 'none', conflicts: 0 };
      cur.rows.push(r);
      cur.conflicts++;
      const sev = r.Severity ?? 'none';
      if ((SEV_ORDER[sev] ?? 0) > (SEV_ORDER[cur.severity] ?? 0)) cur.severity = sev;
    }
  }
  if (cur && cur.rows.length > 0) groups.push(cur);
  return groups;
}
