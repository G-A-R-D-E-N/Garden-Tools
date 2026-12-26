import { vi } from 'vitest';

interface SchemaEntry { path: string; targets?: string[]; nullable?: boolean; repeated?: boolean; kind?: string; members?: { path: string; formlink_fields?: SchemaEntry[] }[]; names?: { name: string }[] }
interface SchemaRecord { signature: string; fields?: SchemaEntry[]; formlink_fields?: SchemaEntry[]; formlink_lists?: SchemaEntry[] }
interface SchemaDoc { records: SchemaRecord[]; keyword_records: { record: string }[] }

export interface SchemaView { bases: string[]; members: string[]; targets: Map<string, string[]>; names: Map<string, string[]>; required: string[] }

const SCHEMA_PATH = '../../../Radicle/schema/fallout4/fields.json';

export async function loadSchema(signatures: readonly string[]): Promise<Map<string, SchemaView>> {
  const fs = await vi.importActual<{ readFileSync: (path: string, enc: 'utf8') => string }>('node:fs');
  const doc = JSON.parse(fs.readFileSync(SCHEMA_PATH, 'utf8')) as SchemaDoc;
  const out = new Map<string, SchemaView>();
  for (const sig of signatures) {
    const record = doc.records.find(r => r.signature === sig);
    if (!record) throw new Error(`fields.json has no ${sig}`);
    const bases = new Set<string>();
    const members = new Set<string>();
    const targets = new Map<string, string[]>();
    const names = new Map<string, string[]>();
    const required = new Set<string>(doc.keyword_records.some(k => k.record === sig) ? ['Keywords'] : []);
    const entries = [...(record.fields ?? []), ...(record.formlink_fields ?? []), ...(record.formlink_lists ?? [])];
    const grouped = entries.flatMap(e => e.kind === 'subrecord_group' ? (e.members ?? []).flatMap(m => m.formlink_fields ?? []) : []);
    for (const entry of [...entries, ...grouped]) {
      const baseOf = (path: string) => path.slice(path.indexOf('\\') + 1);
      const base = baseOf(entry.path);
      bases.add(base);
      for (const member of entry.kind === 'counted_array' ? entry.members ?? [] : []) members.add(baseOf(member.path));
      if (entry.targets) targets.set(base, entry.targets);
      if (entry.nullable === false) required.add(base);
      if (entry.names) names.set(base, entry.names.map(n => n.name));
    }
    out.set(sig, { bases: [...bases], members: [...members], targets, names, required: [...required] });
  }
  return out;
}
