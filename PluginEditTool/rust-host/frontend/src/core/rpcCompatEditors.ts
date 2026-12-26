import { list, num, parseJsonLoose, str, type Row } from './rpcCompatPick';

const isArchive = (name: string) => name.endsWith('.ba2') || name.endsWith('.bsa');

function assetProvider(raw: unknown, assetPath: string): Row | null {
  if (!raw || typeof raw !== 'object') return null;
  const p = raw as Row;
  const kind = str(p, 'Kind', 'kind') ?? '';
  const provider = str(p, 'Provider', 'label', 'provider') ?? '';
  const container = str(p, 'Container', 'archivePath', 'path') ?? provider;
  return {
    ...p,
    Kind: kind === 'loose' || kind === 'ba2' ? kind : isArchive(container.toLowerCase()) ? 'ba2' : 'loose',
    Provider: provider,
    Container: container,
    Inner: str(p, 'Inner', 'inner') ?? assetPath,
  };
}

function extractedTo(obj: Row): unknown {
  const loosePath = (obj.loose as { path?: unknown } | null | undefined)?.path;
  const fallback = obj.extracted === true && typeof loosePath === 'string' ? loosePath : null;
  return obj.ExtractedTo ?? obj.extractedPath ?? fallback;
}

/** Rust nif.ResolveAsset reply -> the shape assetSources / VoiceFiles expect. */
export function adaptResolveAsset(value: unknown): string | undefined {
  const parsed = parseJsonLoose(value);
  if (!parsed || typeof parsed !== 'object' || Array.isArray(parsed)) return undefined;
  const obj = parsed as Row;
  const assetPath = str(obj, 'path') ?? '';
  const winner = assetProvider(obj.Winner ?? obj.winner, assetPath);
  const rawOthers = Array.isArray(obj.Others) ? obj.Others : list(obj.others);
  const others = rawOthers.map(raw => assetProvider(raw, assetPath)).filter((p): p is Row => p !== null);
  const denied = obj.Found === false || obj.found === false;
  const found = obj.Found === true || obj.found === true || (!denied && winner !== null);
  return JSON.stringify({ ...obj, Found: found, Winner: winner, Others: others, ExtractedTo: extractedTo(obj) });
}

/** Rust material.Inspect fields (add the missing `section`) so MaterialEditor renders them. */
export function adaptMaterialInspect(value: unknown): string | undefined {
  const raw = value as { fields?: Row[] };
  if (!Array.isArray(raw.fields)) return undefined;
  return JSON.stringify({
    ...raw,
    fields: raw.fields.map(f => ({
      ...f,
      section: f.section === 'header' || f.section === 'material' ? f.section : 'material',
    })),
  });
}

const DESCRIPTOR_KINDS = new Set<unknown>(['scalar', 'link', 'colour', 'flags', 'text']);
const finite = (value: unknown): number => (Number.isFinite(value) ? value as number : 0);

function descriptor(d: Row, values: Row) {
  const name = str(d, 'name') ?? '';
  const value = values[name];
  const inferred = typeof value === 'number' ? 'scalar' : 'text';
  return {
    ...d,
    name,
    label: str(d, 'label') || name,
    kind: DESCRIPTOR_KINDS.has(d.kind) ? d.kind : inferred,
    minimum: finite(d.minimum),
    maximum: finite(d.maximum),
    multiple: typeof d.multiple === 'boolean' ? d.multiple : Array.isArray(value),
    targets: list(d.targets),
  };
}

/** Rust cell.GetCellProperties / GetWorldProperties descriptors (fill the missing fields). */
export function adaptCellProperties(value: unknown): string | undefined {
  const raw = value as { descriptors?: Row[]; values?: Row };
  if (!Array.isArray(raw.descriptors)) return undefined;
  const values = raw.values && typeof raw.values === 'object' ? raw.values : {};
  return JSON.stringify({ ...raw, descriptors: raw.descriptors.map(d => descriptor(d, values)) });
}

type SavePlugin = { name?: string; isLight?: boolean; missing?: boolean };

const missingNames = (given: unknown, plugins: SavePlugin[], light: boolean): unknown[] => {
  if (Array.isArray(given)) return given;
  return plugins
    .filter(p => p.missing && Boolean(p.isLight) === light && typeof p.name === 'string')
    .map(p => p.name);
};

function saveHeader(header: unknown): unknown {
  if (!header || typeof header !== 'object') return header;
  const raw = header as Row;
  return {
    ...raw,
    saveVersion: raw.saveVersion ?? raw.version ?? 0,
    playerLevel: raw.playerLevel ?? raw.level ?? 0,
  };
}

/** Rust save.AnalyzeSave -> full classic SaveAnalysis shape (missing arrays and header aliases). */
export function adaptSaveAnalysis(value: unknown): Row | undefined {
  const raw = value as Row;
  if (!raw.health || typeof raw.health !== 'object') return undefined;
  const health = raw.health as Row;
  const plugins = list(raw.plugins) as SavePlugin[];
  return {
    ...raw,
    fileSize: num(raw, 'fileSize') ?? 0,
    activeLoadOrderCount: num(raw, 'activeLoadOrderCount') ?? 0,
    pluginCheck: raw.pluginCheck ?? { available: false, source: '', reason: null, loadOrder: [] },
    header: saveHeader(raw.header),
    health: {
      ...health,
      missingPlugins: missingNames(health.missingPlugins, plugins, false),
      missingLightPlugins: missingNames(health.missingLightPlugins, plugins, true),
      unattachedInstanceIds: list(health.unattachedInstanceIds),
    },
    plugins,
    scripts: list(raw.scripts),
    activeThreads: list(raw.activeThreads),
    globals: list(raw.globals),
    changeForms: list(raw.changeForms),
    changeFormsTruncated: Boolean(raw.changeFormsTruncated),
  };
}
