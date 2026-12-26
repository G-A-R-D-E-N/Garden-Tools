import type { ConflictFieldRow, ScalarPresentation } from './hosts/conflicts';
import { num, parseJsonLoose, str, type Row } from './rpcCompatPick';

const OFFICIAL_PLUGIN = /^(fallout4|dlcrobot|dlccoast|dlcworkshop0[123]|dlcnukaworld|dlcultrahighresolution)\.esm$/i;
const isOfficialPlugin = (name: string) => OFFICIAL_PLUGIN.test(name) || /^cc.*\.(esm|esp|esl)$/i.test(name);
const pluginKindOf = (name: string): 'light' | 'master' | 'plugin' =>
  /\.esl$/i.test(name) ? 'light' : /\.esm$/i.test(name) ? 'master' : 'plugin';
const pluginFromFormKey = (formKey: string) => {
  const at = formKey.indexOf(':');
  return at >= 0 ? formKey.slice(at + 1) : '';
};
const flag = (row: Row, ...keys: string[]) => keys.some(k => row[k] === true);

function pluginKind(row: Row, name: string): string {
  const explicit = str(row, 'Kind');
  if (explicit !== undefined) return explicit;
  if (flag(row, 'IsLight') || row.kind === 'light') return 'light';
  if (flag(row, 'IsMaster') || row.kind === 'master') return 'master';
  return pluginKindOf(name);
}

const editablePlugin = (row: Row, name: string): boolean => {
  const explicit = [row.Editable, row.editable].find((v): v is boolean => typeof v === 'boolean');
  return explicit ?? !isOfficialPlugin(name);
};

function pluginRow(entry: unknown, index: number) {
  if (typeof entry === 'string') {
    return {
      Name: entry, Kind: pluginKindOf(entry), LoadOrder: index, Editable: !isOfficialPlugin(entry),
      Localized: false, Size: 0, Pending: false,
    };
  }
  const row = (entry && typeof entry === 'object' ? entry : {}) as Row;
  const name = str(row, 'Name', 'name', 'Key') ?? '';
  return {
    ...row,
    Name: name,
    Kind: pluginKind(row, name),
    LoadOrder: num(row, 'LoadOrder', 'Index') ?? index,
    Editable: editablePlugin(row, name),
    Localized: flag(row, 'Localized', 'IsLocalized', 'localized'),
    Size: num(row, 'Size', 'size') ?? 0,
    Pending: flag(row, 'Pending', 'pending'),
  };
}

/** Rust backend.GetActivePlugins string[] -> classic ActivePlugin[] JSON string. */
export function adaptActivePlugins(value: unknown): string | undefined {
  const parsed = parseJsonLoose(value);
  return Array.isArray(parsed) ? JSON.stringify(parsed.map(pluginRow)) : undefined;
}

type WorkspacePlugins = {
  plugins?: { name: string; dirty?: boolean }[];
  loaded?: { Name: string; Kind: string; Localized: boolean }[];
};

/** Load-order names plus workspace.ListDirtyPlugins: pending edits, header kinds, and open plugins outside the load order. */
export function mergeWorkspacePlugins(active: unknown, workspace: unknown): unknown {
  const names = parseJsonLoose(active);
  if (!Array.isArray(names)) return active;
  const { plugins = [], loaded = [] } = (workspace ?? {}) as WorkspacePlugins;
  const key = (name: string) => name.toLowerCase();
  const headers = new Map(loaded.map(row => [key(row.Name), row]));
  const dirty = new Set(plugins.filter(p => p.dirty).map(p => key(p.name)));
  const listed = new Set((names as string[]).map(key));
  const opened = plugins.map(p => p.name).filter(name => !listed.has(key(name)));
  return [...names as string[], ...new Set(opened)].map(Name => (
    { ...headers.get(key(Name)), Name, Pending: dirty.has(key(Name)) }
  ));
}

function recordRow(entry: unknown) {
  if (!entry || typeof entry !== 'object') return entry;
  const row = entry as Row;
  const formKey = str(row, 'FormKey', 'formKey') ?? '';
  return {
    ...row,
    FormKey: formKey,
    EditorID: str(row, 'EditorID', 'editorId') ?? '',
    Type: str(row, 'Type', 'signature') ?? '',
    Plugin: str(row, 'Plugin', 'plugin') ?? pluginFromFormKey(formKey),
  };
}

/** Rust backend.GetRecordsOfType `{ total, rows }` -> classic record rows JSON string. */
export function adaptRecordsOfType(value: unknown): string | undefined {
  const parsed = parseJsonLoose(value);
  const rows = Array.isArray(parsed) ? parsed : (parsed as { rows?: unknown } | null)?.rows;
  return Array.isArray(rows) ? JSON.stringify(rows.map(recordRow)) : undefined;
}

interface VersionCell {
  path: string; value: string; editable: boolean; ref?: boolean; available?: boolean; presentation?: ScalarPresentation | null;
}
interface RawSubrecord { signature: string; value: string; digest: string }

function fieldOrder(columns: VersionCell[][]): string[] {
  const order: string[] = [];
  for (const cells of columns) {
    let at = -1;
    for (const { path } of cells) {
      const found = order.indexOf(path);
      if (found >= 0) at = found;
      else order.splice(++at, 0, path);
    }
  }
  return order;
}

function statuses(values: (string | undefined)[]): string[] {
  const present = values.filter(v => v !== undefined);
  const agree = present.every(v => v === present[0]);
  const first = values.findIndex(v => v !== undefined);
  const last = values.reduce<number>((at, v, i) => (v === undefined ? at : i), -1);
  return values.map((v, i) => {
    if (v === undefined) return 'notdefined';
    if (present.length === 1) return 'only';
    if (agree) return i === first ? 'master' : 'identical';
    if (i === last) return 'win';
    if (i === first) return 'master';
    return v === values[last] ? 'override' : 'lose';
  });
}

function fieldRow(path: string, cells: (VersionCell | undefined)[]): ConflictFieldRow {
  const set = cells.map(c => (c?.available === false ? undefined : c?.value));
  const present = set.filter(v => v !== undefined);
  const differs = present.length > 0 && (present.length !== set.length || present.some(v => v !== present[0]));
  const sample = cells.find(c => c !== undefined);
  return {
    Field: path, DisplayLabel: path, Level: 0,
    Values: cells.map(c => c?.value ?? ''), Editable: cells.map(c => c?.editable === true),
    Differs: differs, Statuses: statuses(set), Severity: differs ? 'conflict' : 'none',
    Kind: sample?.ref ? 'FormID' : 'Value', Group: 'Semantic', GroupLabel: 'Semantic fields',
    IsSummary: false, HasChildren: false, EditKind: sample?.ref ? 'Ref' : 'Text',
    EnumOptions: null, RefType: null, RefTypes: null, Presentation: sample?.presentation ?? undefined,
  };
}

function fieldRows(versions: Row[]): ConflictFieldRow[] {
  const columns = versions.map(v => (Array.isArray(v.fields) ? v.fields as VersionCell[] : []));
  const byPath = columns.map(cells => new Map(cells.map(c => [c.path, c])));
  return fieldOrder(columns).map(path => fieldRow(path, byPath.map(cells => cells.get(path))));
}

function rawRow(
  field: string, label: string, values: string[], compared: (string | undefined)[], summary: boolean, hasChildren: boolean,
): ConflictFieldRow {
  const differs = compared.some(v => v !== compared[0]);
  return {
    Field: field, DisplayLabel: label, Level: summary ? 0 : 1, Values: values, Editable: values.map(() => false),
    Differs: differs, Statuses: summary ? [] : statuses(compared), Severity: differs ? 'conflict' : 'none',
    Kind: 'Value', Group: 'Raw', GroupLabel: 'Raw record', IsSummary: summary, HasChildren: hasChildren,
    EditKind: 'Text', EnumOptions: null, RefType: null, RefTypes: null,
  };
}

/** One row per subrecord signature and occurrence, under a row counting each version's subrecords. */
function rawRows(versions: Row[]): ConflictFieldRow[] {
  const slots = new Map<string, { signature: string; ordinal: number }>();
  const columns = versions.map(version => {
    const seen = new Map<string, number>();
    const entries = Array.isArray(version.raw) ? version.raw as RawSubrecord[] : [];
    return new Map(entries.map(entry => {
      const ordinal = seen.get(entry.signature) ?? 0;
      seen.set(entry.signature, ordinal + 1);
      const field = `Subrecords\\${entry.signature}[${ordinal}]`;
      slots.set(field, { signature: entry.signature, ordinal });
      return [field, entry] as const;
    }));
  });
  if (slots.size === 0) return [];
  const counts = columns.map(column => String(column.size));
  const rows = [...slots]
    .sort(([, a], [, b]) => (a.signature === b.signature ? a.ordinal - b.ordinal : a.signature < b.signature ? -1 : 1))
    .map(([field, { signature, ordinal }]) => rawRow(
      field, ordinal === 0 ? signature : `${signature} [${ordinal}]`,
      columns.map(column => column.get(field)?.value ?? ''), columns.map(column => column.get(field)?.digest), false, false,
    ));
  return [rawRow('Subrecords', 'Subrecords', counts, counts, true, true), ...rows];
}

function versionMatrix(entries: unknown[], formKey: unknown): string {
  const versions = entries.filter((row): row is Row => !!row && typeof row === 'object' && !!str(row as Row, 'plugin', 'Plugin'));
  const plugins = versions.map(row => str(row, 'plugin', 'Plugin')!);
  const first: Row = versions[0] ?? {};
  const rows = [...fieldRows(versions), ...rawRows(versions)];
  const differs = rows.some(row => row.Differs && !row.HasChildren);
  return JSON.stringify({
    FormKey: str(first, 'formKey', 'FormKey') ?? (typeof formKey === 'string' ? formKey : ''),
    EditorID: str(versions[versions.length - 1] ?? {}, 'editorId', 'EditorID') ?? '',
    Type: str(first, 'signature', 'Type') ?? '',
    Winner: plugins[plugins.length - 1] ?? '',
    Plugins: plugins,
    Flags: versions.map(v => num(v, 'flags')),
    Rows: rows,
    Level: plugins.length < 2 ? 'onlyone' : differs ? 'conflict' : 'override',
    FieldsUnavailable: versions.some(v => Array.isArray(v.fields)) ? undefined : true,
  });
}

/** Rust backend.GetConflictMatrix (plugin versions with their fields) -> classic ConflictMatrix JSON string. */
export function adaptConflictMatrix(value: unknown, formKey?: unknown): string | undefined {
  const parsed = parseJsonLoose(value);
  if (Array.isArray(parsed)) return versionMatrix(parsed, formKey);
  if (!Array.isArray((parsed as { Rows?: unknown } | null)?.Rows)) return undefined;
  return typeof value === 'string' ? value : JSON.stringify(parsed);
}

function gridRow(row: Row, links: string[]) {
  const formKey = str(row, 'formKey') ?? '';
  const flags = num(row, 'flags');
  const cells = [formKey, str(row, 'signature') ?? '', str(row, 'name') ?? '',
    flags === undefined ? '' : String(flags), row.deleted ? 'Yes' : 'No',
    ...links.map(path => str((row.links ?? {}) as Row, path) ?? '')];
  return { formKey, editorId: str(row, 'editorId') ?? '', cells, editable: cells.map(() => false) };
}

/** A column per field path; a cell is editable only where that record's own cell is. */
function fieldGrid(source: Row[]) {
  const lists = source.map(row => (Array.isArray(row.fields) ? row.fields as VersionCell[] : []));
  const paths = fieldOrder(lists).filter(path => !path.startsWith('Authoring\\'));
  const presentations: Record<string, ScalarPresentation> = {};
  for (const cell of lists.flat()) if (cell.presentation) presentations[cell.path] ??= cell.presentation;
  const rows = source.map((row, i) => {
    const cells = new Map(lists[i].map(c => [c.path, c]));
    const formKey = str(row, 'formKey') ?? '';
    return {
      formKey, editorId: str(row, 'editorId') ?? '',
      cells: [formKey, ...paths.map(path => cells.get(path)?.value ?? '')],
      editable: [false, ...paths.map(path => cells.get(path)?.editable === true)],
    };
  });
  return { columns: ['FormKey', ...paths], rows, presentations };
}

/** Rust backend.GetRecordsGrid `{ total, rows }` -> classic Spreadsheet `GridData`. */
export function adaptRecordsGrid(value: unknown): unknown {
  let parsed: unknown = value;
  if (typeof value === 'string') {
    try { parsed = JSON.parse(value); } catch { return value; }
  }
  const raw = parsed as { total?: number; offset?: number; columns?: unknown; rows?: Row[] } | null;
  if (!raw || typeof raw !== 'object' || Array.isArray(raw.columns) || !Array.isArray(raw.rows)) return value;
  const links = [...new Set(raw.rows.flatMap(row => Object.keys((row.links ?? {}) as Row)))];
  const grid = raw.rows.some(row => Array.isArray(row.fields)) ? fieldGrid(raw.rows) : {
    columns: ['FormKey', 'Signature', 'Name', 'Flags', 'Deleted', ...links],
    rows: raw.rows.map(row => gridRow(row, links)),
  };
  return JSON.stringify({
    ...grid,
    total: num(raw as Row, 'total') ?? grid.rows.length,
    offset: num(raw as Row, 'offset') ?? 0,
  });
}

type RawSearchHit = { formKey?: string; editorId?: string | null; signature?: string; plugin?: string };

/** Rust records.SearchRecords `{ hits: [...] }` -> classic `SearchHit[]` JSON string. */
export function adaptSearchHits(value: unknown): string | undefined {
  const hits = (value as { hits?: unknown }).hits;
  if (!Array.isArray(hits)) return undefined;
  return JSON.stringify((hits as RawSearchHit[]).map(hit => ({
    FormKey: hit.formKey ?? '',
    EditorID: hit.editorId ?? '',
    Type: hit.signature ?? '',
    Plugin: hit.plugin ?? '',
  })));
}
