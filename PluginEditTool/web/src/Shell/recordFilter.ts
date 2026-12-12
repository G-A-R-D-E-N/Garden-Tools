import type { Backend } from '../core/backend';

export const FILTER_LIMIT = 500;

export const FILTER_CATEGORIES = [
  ['only_one', 'Only one'], ['no_conflict', 'No conflict'], ['benign', 'Benign'],
  ['override', 'Override'], ['conflict', 'Conflict'], ['critical', 'Critical'],
] as const;

export const FILTER_ROLES = [
  ['master', 'Master'], ['identical_to_master', 'Identical to master'], ['override', 'Override'],
  ['identical_to_master_wins', 'Identical to master, wins'], ['wins', 'Conflict wins'], ['loses', 'Conflict loses'],
] as const;

export const FILTER_FLAGS = [
  ['persistent', 'Persistent'], ['initially_disabled', 'Initially disabled'],
  ['visible_when_distant', 'Visible when distant'], ['injected', 'Injected'],
] as const;

export interface RecordFilter {
  signatures: string;
  text: string;
  plugin: string;
  categories: string[];
  roles: string[];
  deleted: boolean;
  itm: boolean;
  flags: string[];
  bases: string;
}

export const emptyFilter = (): RecordFilter => ({
  signatures: '', text: '', plugin: '', categories: [], roles: [], deleted: false, itm: false, flags: [], bases: '',
});

export const conflictsOnlyFilter = (): RecordFilter => ({
  ...emptyFilter(), roles: ['identical_to_master_wins', 'wins', 'loses'],
});

export const cleaningFilter = (): RecordFilter => ({ ...emptyFilter(), deleted: true, itm: true });

export const parseSignatures = (text: string): string[] =>
  text.split(/[\s,]+/).filter(Boolean).map(s => s.toUpperCase());

export const signaturesValid = (text: string): boolean => parseSignatures(text).every(s => s.length === 4);

export const isFilterEmpty = (f: RecordFilter): boolean =>
  !f.signatures.trim() && !f.text.trim() && !f.plugin && f.categories.length === 0 && f.roles.length === 0
  && !f.deleted && !f.itm && f.flags.length === 0 && !f.bases.trim();

export const toggled = (list: string[], value: string): string[] =>
  list.includes(value) ? list.filter(v => v !== value) : [...list, value];

export const filterArgs = (f: RecordFilter, offset = 0): Parameters<Backend['SearchRecords']> => [
  f.text.trim(), parseSignatures(f.signatures).join(','), '', '', '', '', '', f.categories.join(','), FILTER_LIMIT, 'en',
  false, f.roles.join(','), f.plugin, f.deleted, f.itm, offset, f.flags.join(','), parseSignatures(f.bases).join(','),
];

export type FilterSpecResult = { filter: RecordFilter; error?: undefined } | { filter?: undefined; error: string };

const invalid = (error: string): FilterSpecResult => ({ error: `InvalidFilter: ${error}` });

const addIds = (list: string[], value: string, table: readonly (readonly [string, string])[]): string | null => {
  for (const word of value.split(/[,\s]+/).filter(Boolean).map(w => w.toLowerCase())) {
    if (!table.some(([id]) => id === word)) return word;
    if (!list.includes(word)) list.push(word);
  }
  return null;
};

const flagValue = (value: string): boolean | null => {
  const word = value.toLowerCase();
  if (['', '1', 'true', 'yes', 'on'].includes(word)) return true;
  return ['0', 'false', 'no', 'off'].includes(word) ? false : null;
};

// Invariant: the grammar matches CkCli.cpp:parseRecordFilterSpec, which validates the same spec before launch.
export function parseFilterSpec(spec: string): FilterSpecResult {
  const filter = emptyFilter();
  for (const item of spec.split(';')) {
    if (!item.trim()) continue;
    const at = item.indexOf('=');
    const key = (at < 0 ? item : item.slice(0, at)).trim().toLowerCase();
    const value = at < 0 ? '' : item.slice(at + 1).trim();
    if (key === 'signature' || key === 'sig' || key === 'type' || key === 'base') {
      const bad = parseSignatures(value).find(s => s.length !== 4);
      if (bad) return invalid(`signature '${bad}' is not four characters, such as NPC_`);
      const field = key === 'base' ? 'bases' : 'signatures';
      filter[field] = [filter[field], ...parseSignatures(value)].filter(Boolean).join(', ');
    } else if (key === 'text') filter.text = value;
    else if (key === 'plugin') filter.plugin = value;
    else if (key === 'category' || key === 'role' || key === 'flag') {
      const lists = { category: [filter.categories, FILTER_CATEGORIES], role: [filter.roles, FILTER_ROLES],
        flag: [filter.flags, FILTER_FLAGS] } as const;
      const bad = addIds(lists[key][0], value, lists[key][1]);
      if (bad) return invalid(`${key} '${bad}' is not a known id`);
    } else if (key === 'deleted' || key === 'itm') {
      const flag = flagValue(value);
      if (flag === null) return invalid(`${key} takes true or false, not '${value}'`);
      filter[key] = flag;
    } else if (key === 'preset') {
      const name = value.toLowerCase();
      if (name === 'conflicts') addIds(filter.roles, conflictsOnlyFilter().roles.join(','), FILTER_ROLES);
      else if (name === 'cleaning') { filter.deleted = true; filter.itm = true; }
      else return invalid(`preset '${name}' is not conflicts or cleaning`);
    } else return invalid(`unknown key '${key}'`);
  }
  return isFilterEmpty(filter) ? invalid('the filter has no criteria') : { filter };
}
