type HostObject = Record<string, (...args: unknown[]) => Promise<unknown>>;
type Handler = (...args: unknown[]) => Promise<unknown>;

interface Matrix {
  Type?: string;
  Plugins?: string[];
  Flags?: Array<number | null>;
  Rows?: Array<{ Field: string; Values: string[] }>;
}

interface Grid {
  columns?: string[];
  rows: Array<{ formKey: string; editorId: string; cells: string[]; editable?: boolean[] }>;
}

type ReferenceRow = Record<'formKey' | 'plugin' | 'sourcePlugin' | 'editorId' | 'signature', string | null | undefined>;

// Same order as the worker's FLAG_KEYS: persistent, visible when distant, initially disabled, deleted.
const FLAG_BITS = [0x400, 0x8000, 0x800, 0x20];
const FORM_KEY = /^[0-9a-fA-F]{1,8}:.+$/;

function parse<T>(value: unknown): T {
  return (typeof value === 'string' ? JSON.parse(value) : value) as T;
}

function sameKey(left: string, right: string): boolean {
  const key = (text: string) => {
    const at = text.indexOf(':');
    return `${parseInt(text.slice(0, at), 16)}${text.slice(at).toLowerCase()}`;
  };
  return key(left) === key(right);
}

/** The items of one list field in one version, in list order. */
function listItems(values: Array<[string, string]>, path: string) {
  const prefix = `${path}[`;
  return values
    .filter(([field]) => field.startsWith(prefix) && /^\d+\]$/.test(field.slice(prefix.length)))
    .map(([field, value]) => ({ index: parseInt(field.slice(prefix.length), 10), value }))
    .sort((a, b) => a.index - b.index);
}

/** Turns a short field name such as `Keywords` into the schema path of that list. */
function listPath(paths: string[], field: string): string {
  if (field.includes('\\')) return field;
  const suffix = `\\${field.toLowerCase()}`;
  const count = '\\Count';
  const found = paths.find(p => p.endsWith(count) && p.slice(0, -count.length).toLowerCase().endsWith(suffix));
  return found ? found.slice(0, -count.length) : field;
}

function requireIndex(index: unknown, method: string): void {
  if (!Number.isInteger(index) || (index as number) < 0) throw new Error(`${method} needs a whole, non-negative index`);
}

/** Maps the calls a JavaScript script makes onto the host operations the editor itself uses. */
export function createScriptInvoke(backend: object, records: object | undefined, writable: (plugin: string) => boolean) {
  const host = backend as HostObject;
  const lookup = records as HostObject | undefined;

  async function version(plugin: string, formKey: string) {
    const matrix = parse<Matrix>(await host.GetConflictMatrix(formKey));
    const column = (matrix.Plugins ?? []).findIndex(name => name.toLowerCase() === plugin.toLowerCase());
    if (column < 0) throw new Error(`RecordNotFound: the record is not present in ${plugin}`);
    const rows = matrix.Rows ?? [];
    return {
      signature: matrix.Type ?? '',
      flags: matrix.Flags?.[column],
      paths: rows.map(row => row.Field),
      values: rows.map((row): [string, string] => [row.Field, row.Values[column] ?? '']).filter(([, value]) => value !== ''),
    };
  }

  async function formList(plugin: string, formKey: string, method: string) {
    const found = await version(plugin, formKey);
    if (found.signature !== 'FLST') throw new Error(`${method} needs a FLST record`);
    return found;
  }

  async function formKeyOf(value: string): Promise<string> {
    if (FORM_KEY.test(value)) return value;
    const found = parse<{ formKey?: string } | undefined>(await lookup?.FindByEditorId(value));
    if (!found?.formKey) throw new Error(`'${value}' is not a FormKey and no loaded record has that EditorID`);
    return found.formKey;
  }

  const adapted = {
    SetField: (plugin: string, formKey: string, path: string, value: string) =>
      ['edid', 'editorid'].includes(path.toLowerCase())
        ? host.SetRecordEditorId(plugin, formKey, value)
        : host.SetField(plugin, formKey, path, value),

    SetRecordName: async (plugin: string, formKey: string, name: string) => {
      if (!name) throw new Error('SetRecordName needs non-empty text');
      const { signature } = await version(plugin, formKey);
      return host.SetField(plugin, formKey, `${signature}\\Full`, name);
    },

    // Constraint: take the stamp before reading, so the host refuses a write computed from older data.
    SetRecordFlags: async (plugin: string, formKey: string, ...wanted: Array<boolean | null>) => {
      const stamp = await host.GetEditStamp(plugin);
      let { flags } = await version(plugin, formKey);
      if (typeof flags !== 'number') throw new Error('SetRecordFlags could not read the current flags');
      for (const [i, bit] of FLAG_BITS.entries()) {
        if (wanted[i] === true) flags = (flags | bit) >>> 0;
        else if (wanted[i] === false) flags = (flags & ~bit) >>> 0;
      }
      return host.SetRecordFlags(plugin, formKey, flags, stamp);
    },

    AddListItem: async (plugin: string, formKey: string, field: string, value: string) => {
      const { paths } = await version(plugin, formKey);
      return host.AddListItem(plugin, formKey, listPath(paths, field), await formKeyOf(value));
    },

    RemoveListItem: async (plugin: string, formKey: string, field: string, value: string) => {
      const stamp = await host.GetEditStamp(plugin);
      const { paths, values } = await version(plugin, formKey);
      const path = listPath(paths, field);
      const target = await formKeyOf(value);
      const found = listItems(values, path).find(item => sameKey(item.value, target));
      if (!found) throw new Error(`${value} is not in ${path}`);
      return host.RemoveFormLinkListElement(plugin, formKey, path, found.index, stamp);
    },

    GetFormListEntries: async (plugin: string, formKey: string) => {
      const { values } = await formList(plugin, formKey, 'GetFormListEntries');
      const entries = listItems(values, 'FLST\\Items').map(item => item.value);
      return { formKey, count: entries.length, entries };
    },

    AddFormListEntry: async (plugin: string, formKey: string, entry: string, index?: number) => {
      if (index !== undefined) requireIndex(index, 'AddFormListEntry');
      await formList(plugin, formKey, 'AddFormListEntry');
      const target = await formKeyOf(entry);
      return index === undefined
        ? host.AddListItem(plugin, formKey, 'FLST\\Items', target)
        : host.InsertFormLinkListElement(plugin, formKey, 'FLST\\Items', index, target);
    },

    RemoveFormListEntry: async (plugin: string, formKey: string, index: number) => {
      requireIndex(index, 'RemoveFormListEntry');
      const stamp = await host.GetEditStamp(plugin);
      await formList(plugin, formKey, 'RemoveFormListEntry');
      return host.RemoveFormLinkListElement(plugin, formKey, 'FLST\\Items', index, stamp);
    },

    // Nine arguments reach the plain search, which takes any limit; sixteen reach the filtered one, which pages by offset.
    SearchRecords: (text: string, signature: string, formKey: string, contains: string, editorId: string, offset = 0) =>
      formKey || contains || editorId
        ? host.SearchRecords(text, signature, formKey, contains, editorId, '', '', '', 500, '', false, '', '', false, false, offset)
        : host.SearchRecords(text, signature, '', '', '', '', '', '', Number.MAX_SAFE_INTEGER),

    GetPluginRecordTypes: async (plugin: string) =>
      parse<Array<string | { signature: string; count: number }>>(await host.GetPluginRecordTypes(plugin))
        .map(row => (typeof row === 'string' ? row : `${row.signature} (${row.count})`)),

    // The host grid names the full name 'Name'; scripts address it by its field path.
    GetRecordsGrid: async (plugin: string, signature: string, limit: number, offset: number) => {
      const grid = parse<Grid>(await host.GetRecordsGrid(plugin, signature, limit, offset));
      const columns = grid.columns;
      const edit = writable(plugin);
      if (columns?.includes('EDID')) {
        return { ...grid, rows: grid.rows.map(row => ({ ...row, editable: columns.map((_, i) => edit && row.editable?.[i] === true) })) };
      }
      if (!columns?.includes('Name')) return grid;
      return {
        ...grid,
        columns: ['EDID', ...columns.map(c => (c === 'Name' ? `${signature}\\Full` : c))],
        rows: grid.rows.map(row => ({
          ...row,
          cells: [row.editorId, ...row.cells],
          editable: [edit, ...columns.map(c => c === 'Name' && edit)],
        })),
      };
    },

    GetReferencedBy: async (formKey: string) => {
      const rows = parse<ReferenceRow[]>(await host.GetReferencedBy(formKey));
      const unique = new Map(rows.map(row => [String(row.formKey).toLowerCase(), {
        Plugin: row.sourcePlugin ?? row.plugin ?? '',
        FormKey: row.formKey ?? '',
        EditorID: row.editorId ?? '',
        Type: row.signature ?? '',
      }]));
      return [...unique.values()];
    },
  };

  return (method: string, args: unknown[]): Promise<unknown> =>
    Object.hasOwn(adapted, method)
      ? (adapted[method as keyof typeof adapted] as Handler)(...args)
      : host[method](...args);
}
