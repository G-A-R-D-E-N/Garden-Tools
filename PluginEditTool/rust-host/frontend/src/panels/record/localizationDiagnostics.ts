import type { StringLookupRow, StringTableInfo } from '../../core/backend';

const TABLE_KINDS = ['STRINGS', 'DLSTRINGS', 'ILSTRINGS'];

export function parseStringIdSearch(text: string): number | null {
  if (!/^(\d+|0x[0-9a-f]{1,8})$/i.test(text)) return null;
  return Number(text);
}

interface WarningSource {
  plugin: string;
  language: string;
  localized: boolean;
  listed: boolean;
  tables: StringTableInfo[];
  lookup: StringLookupRow[] | null;
}

export function stringWarnings({ plugin, language, localized, listed, tables, lookup }: WarningSource): string[] {
  const warnings: string[] = [];
  if (localized && listed) {
    const missing = TABLE_KINDS.filter(kind => !tables.some(table => table.kind === kind));
    if (missing.length > 0) {
      warnings.push(`${plugin} is localized but has no ${missing.join(', ')} table for ${language}.`);
    }
  }
  const kinds = [...new Set((lookup ?? []).map(row => row.kind))];
  if (lookup && kinds.length > 1) {
    warnings.push(`Duplicate string ID ${lookup[0].id} appears in several tables (${kinds.join(', ')}).`);
  }
  return warnings;
}
