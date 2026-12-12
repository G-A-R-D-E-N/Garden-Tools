export interface ScriptEntry { name: string; code: string }

export const EXAMPLE_SCRIPTS: readonly ScriptEntry[] = [
  {
    name: 'Example: list records with an empty Full name',
    code: [
      'let empty = 0;',
      'for await (const rec of api.records()) {',
      "  if (rec.get('Full') === '') {",
      '    empty++;',
      "    api.log(rec.plugin, rec.formKey, rec.editorId || '(no EditorID)');",
      '  }',
      '}',
      "api.log('Records with an empty Full name:', empty);",
      '',
    ].join('\n'),
  },
  {
    name: 'Example: prefix the Full name of every record',
    code: [
      "const PREFIX = '[Patched] ';",
      'for await (const rec of api.records()) {',
      "  const name = rec.get('Full');",
      "  if (!name || !rec.canEdit('Full') || name.startsWith(PREFIX)) continue;",
      "  await rec.set('Full', PREFIX + name);",
      '}',
      '',
    ].join('\n'),
  },
  {
    name: 'Example: find records referencing a FormID',
    code: [
      "const TARGET = '000800:Fallout4.esm';",
      'const refs = await api.referencedBy(TARGET);',
      "api.log('Records referencing', TARGET + ':', refs.length);",
      'for (const ref of refs) api.log(ref.Plugin, ref.FormKey, ref.EditorID, ref.Type);',
      '',
    ].join('\n'),
  },
  {
    name: 'Example: copy as override into a patch',
    code: [
      "const PATCH = 'MyPatch.esp';",
      'const sources = api.plugins.filter(name => name !== PATCH);',
      'const found = [];',
      'for await (const rec of api.records({ plugins: sources })) {',
      "  if ((rec.get('Full') || '').includes('Rusty')) found.push(rec);",
      '}',
      "api.log('Copying', found.length, 'records into', PATCH);",
      'await api.copyAsOverrideMany(found, PATCH);',
      '',
    ].join('\n'),
  },
  {
    name: 'Example: create a record in a patch',
    code: [
      "const PATCH = 'MyPatch.esp';",
      "const keyword = await api.createRecord(PATCH, 'KYWD', 'MyNewKeyword');",
      "api.log('Created', keyword.formKey || '(dry run)');",
      '',
    ].join('\n'),
  },
  {
    name: 'Example: add an EditorID prefix',
    code: [
      "const PREFIX = 'MyMod_';",
      'for await (const rec of api.records()) {',
      '  if (!rec.editorId || rec.editorId.startsWith(PREFIX)) continue;',
      '  await rec.setEditorId(PREFIX + rec.editorId);',
      '}',
      '',
    ].join('\n'),
  },
  {
    name: 'Example: restore names from the master',
    code: [
      'for await (const rec of api.records()) {',
      '  const master = await rec.master();',
      "  if (!master || master.plugin === rec.plugin || !rec.canEdit('Full')) continue;",
      "  const original = await master.getPath(rec.signature + '\\\\Full');",
      "  if (original && original !== rec.get('Full')) await rec.set('Full', original);",
      '}',
      '',
    ].join('\n'),
  },
  {
    name: 'Example: remove overrides identical to the previous override',
    code: [
      'for await (const rec of api.records()) {',
      '  const versions = await rec.versions();',
      '  const at = versions.findIndex(v => v.plugin === rec.plugin);',
      '  if (at < 1) continue;',
      '  const mine = JSON.stringify(await versions[at].read());',
      '  const previous = JSON.stringify(await versions[at - 1].read());',
      "  if (mine === previous) {",
      "    api.log('Identical to', versions[at - 1].plugin + ':', rec.formKey);",
      '    await rec.delete();',
      '  }',
      '}',
      '',
    ].join('\n'),
  },
  {
    name: 'Example: look up a record and list its fields',
    code: [
      "const rec = await api.find('IronSword');",
      "if (!rec) api.log('Not found');",
      'else {',
      "  api.log(rec.plugin, rec.formKey, rec.signature);",
      '  const values = await rec.read();',
      "  for (const path of Object.keys(values)) api.log(path, '=', values[path]);",
      '  const overrides = await rec.overrides();',
      "  api.log('Overridden by', overrides.map(o => o.plugin).join(', ') || 'nothing');",
      '}',
      '',
    ].join('\n'),
  },
  {
    name: 'Example: add an entry to a form list',
    code: [
      "const LIST = 'MyFormList';",
      "const ENTRY = '000800:Fallout4.esm';",
      "const list = await api.find(LIST, 'FLST');",
      "if (!list) api.log('No form list named', LIST);",
      'else {',
      '  await list.addFormListEntry(ENTRY);',
      "  api.log('Entries now:', (await list.formListEntries()).length);",
      '}',
      '',
    ].join('\n'),
  },
  {
    name: 'Example: set record flags',
    code: [
      'for await (const rec of api.records()) {',
      "  if (rec.canEdit('EDID')) await rec.setFlags({ initiallyDisabled: false, persistent: true });",
      '}',
      '',
    ].join('\n'),
  },
  {
    name: 'Example: masters and ESL report',
    code: [
      'for (const plugin of api.plugins) {',
      '  const masters = await api.masters(plugin);',
      "  api.log(plugin, 'masters:', masters.map(m => m.name).join(', ') || '(none)');",
      "  api.log(plugin, 'ESL check:', await api.eslEligibility(plugin));",
      '}',
      '',
    ].join('\n'),
  },
  {
    name: 'Example: export records to CSV',
    code: [
      "const rows = [['Plugin', 'FormKey', 'EditorID', 'Name']];",
      'for await (const rec of api.records()) {',
      "  rows.push([rec.plugin, rec.formKey, rec.editorId, rec.get('Full') || '']);",
      '}',
      "api.exportCsv('records.csv', rows);",
      "api.log('Rows:', rows.length - 1, '- use the Save button under the editor');",
      '',
    ].join('\n'),
  },
];

export const SCRIPTS_KEY = 'applyScript.scripts';

export function loadSavedScripts(): ScriptEntry[] {
  try {
    const raw = JSON.parse(localStorage.getItem(SCRIPTS_KEY) ?? '[]') as unknown;
    if (!Array.isArray(raw)) return [];
    return raw.filter((e): e is ScriptEntry =>
      typeof e === 'object' && e !== null && typeof e.name === 'string' && typeof e.code === 'string');
  } catch {
    return [];
  }
}

export function saveScripts(scripts: readonly ScriptEntry[]): void {
  localStorage.setItem(SCRIPTS_KEY, JSON.stringify(scripts));
}
