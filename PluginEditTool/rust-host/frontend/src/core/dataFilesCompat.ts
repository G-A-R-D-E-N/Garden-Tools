/**
 * Maps classic `dataFiles.*` RPCs onto the Rust `assets.*` target.
 */

import type { DataFilesQuery } from './backend';

export type RpcInvoker = (target: string, method: string, args: unknown[]) => Promise<unknown>;

interface RustAssetProvider {
  kind?: string;
  label?: string;
  archivePath?: string | null;
  fullPath?: string;
  isWinner?: boolean;
}

interface RustAssetItem {
  relativePath?: string;
  extension?: string;
  size?: number;
  source?: string;
  archivePath?: string | null;
  winner?: RustAssetProvider | null;
  providers?: RustAssetProvider[];
}

interface RustListAssetsResult {
  roots?: string[];
  total?: number;
  truncated?: boolean;
  partial?: boolean;
  skippedArchives?: string[];
  items?: RustAssetItem[];
}

const CATEGORY_EXTENSIONS: Record<string, string[]> = {
  nif: ['nif', 'tri'],
  swf: ['swf'],
  textures: ['dds', 'png', 'tga'],
  materials: ['bgsm', 'bgem'],
  audio: ['wav', 'xwm', 'fuz', 'lip', 'mp3', 'ogg'],
  hkx: ['hkx'],
  scripts: ['psc', 'pex'],
  ba2: ['ba2'],
};

const EXTENSION_CATEGORY = new Map(
  Object.entries(CATEGORY_EXTENSIONS).flatMap(([category, list]) => list.map(ext => [ext, category] as const)),
);

function categoryForExtensions(extensions: string[]): string {
  const normalized = extensions.map(e => e.trim().toLowerCase().replace(/^\./, '')).filter(Boolean);
  const categories = new Set(normalized.map(ext => EXTENSION_CATEGORY.get(ext) ?? 'other'));
  return categories.size === 1 ? [...categories][0] : 'all';
}

function baseName(filePath: string | null | undefined): string {
  if (!filePath) return '';
  const parts = filePath.replace(/\\/g, '/').split('/');
  return parts[parts.length - 1] ?? '';
}

function normalizePath(p: string): string {
  return p.replace(/\\/g, '/').replace(/^\/+/, '').toLowerCase();
}

function parseValue<T>(raw: unknown): T {
  return (typeof raw === 'string' ? JSON.parse(raw) : raw) as T;
}

async function dataStatus(invokeRpc: RpcInvoker): Promise<string> {
  const raw = await invokeRpc('assets', 'GetAssetRoots', []);
  const parsed = parseValue<{ roots?: unknown[] } | unknown[]>(raw);
  const roots = Array.isArray(parsed) ? parsed : (Array.isArray(parsed?.roots) ? parsed.roots : []);
  return JSON.stringify({ ready: true, noData: roots.length === 0, roots: roots.length });
}

function parseQuery(arg: unknown) {
  const query = (arg && typeof arg === 'object' ? arg : {}) as DataFilesQuery;
  const extensions = (query.extensions ?? []).map(e => e.trim().toLowerCase()).filter(Boolean);
  const folder = normalizePath(query.folder ?? '').replace(/\/+$/, '');
  return {
    extSet: new Set(extensions.map(e => (e.startsWith('.') ? e : `.${e}`))),
    category: categoryForExtensions(extensions),
    searchTokens: (query.text ?? '').trim().toLowerCase().split(/\s+/).filter(Boolean),
    folder,
    folderPrefix: folder ? `${folder.toLowerCase()}/` : '',
    providerFilter: (query.provider ?? '').trim().toLowerCase(),
    conflictsOnly: query.conflictsOnly === true,
    offset: Math.max(0, Number.isFinite(query.offset) ? Number(query.offset) : 0),
    limit: Math.max(1, Math.min(2000, Number.isFinite(query.limit) ? Number(query.limit) : 200)),
  };
}

function hasExtension(item: RustAssetItem, extSet: Set<string>): boolean {
  if (extSet.size === 0) return true;
  const ext = (item.extension ?? '').toLowerCase();
  const dotted = ext ? (ext.startsWith('.') ? ext : `.${ext}`) : '';
  return extSet.has(dotted);
}

function toSources(providers: RustAssetProvider[] | undefined) {
  if (!providers || providers.length < 2) return undefined;
  return providers.map(provider => {
    const kind = provider.kind === 'archive' ? 'archive' as const : 'loose' as const;
    return {
      kind,
      label: (provider.label ?? '').trim() || 'Data',
      path: (kind === 'archive' ? provider.archivePath || provider.fullPath : provider.fullPath) ?? '',
      winner: provider.isWinner === true,
    };
  });
}

function toRow(item: RustAssetItem) {
  const path = normalizePath(item.relativePath ?? '');
  return {
    path,
    pathLower: path.toLowerCase(),
    provider: (item.winner?.label ?? '').trim() || (item.source === 'loose' ? 'Data' : ''),
    archive: baseName(item.archivePath ?? item.winner?.archivePath),
    size: typeof item.size === 'number' ? item.size : 0,
    sources: toSources(item.providers),
  };
}

type AssetRow = ReturnType<typeof toRow>;

function countProviders(rows: AssetRow[]) {
  const counts = new Map<string, number>();
  for (const { provider } of rows) {
    if (provider) counts.set(provider, (counts.get(provider) ?? 0) + 1);
  }
  return [...counts.entries()].map(([name, count]) => ({ name, count })).sort((a, b) => b.count - a.count);
}

function summarizeFolder(rows: AssetRow[], folder: string, folderPrefix: string) {
  const counts = new Map<string, { path: string; name: string; count: number }>();
  let directFiles = 0;
  for (const row of rows) {
    const rest = folderPrefix ? row.path.slice(folderPrefix.length) : row.path;
    const slash = rest.indexOf('/');
    if (slash === -1) {
      directFiles++;
      continue;
    }
    const name = rest.slice(0, slash);
    const childPath = folder ? `${folder}/${name}` : name;
    const key = childPath.toLowerCase();
    const existing = counts.get(key);
    if (existing) existing.count++;
    else counts.set(key, { path: childPath, name, count: 1 });
  }
  return { directFiles, folders: [...counts.values()].sort((a, b) => a.name.localeCompare(b.name)) };
}

async function dataQuery(arg: unknown, invokeRpc: RpcInvoker): Promise<string> {
  const q = parseQuery(arg);
  const refresh = (arg as DataFilesQuery | undefined)?.refresh === true ? [true] : [];

  // Fetch up to 2000 items for the category so client-side folder/token/extension filters work cleanly
  const text = q.searchTokens.length === 1 ? q.searchTokens[0] : '';
  const listArgs = [q.category, text, 2000, q.conflictsOnly, ...refresh];
  const res = parseValue<RustListAssetsResult>(await invokeRpc('assets', 'ListAssets', listArgs));
  const roots = Array.isArray(res?.roots) ? res.roots : [];
  const allItems = Array.isArray(res?.items) ? res.items : [];

  const rows = allItems.filter(item => hasExtension(item, q.extSet)).map(toRow);
  const inFolder = rows.filter(row =>
    (!q.providerFilter || row.provider.toLowerCase() === q.providerFilter)
    && q.searchTokens.every(tok => row.pathLower.includes(tok))
    && row.pathLower.startsWith(q.folderPrefix));
  const { directFiles, folders } = summarizeFolder(inFolder, q.folder, q.folderPrefix);

  return JSON.stringify({
    generation: 1,
    entries: allItems.length,
    noData: roots.length === 0,
    namelessArchives: [],
    truncated: res?.truncated === true,
    partial: res?.partial === true || undefined,
    skippedArchives: res?.skippedArchives?.length ? res.skippedArchives : undefined,
    total: rows.length,
    matched: inFolder.length,
    offset: q.offset,
    directFiles,
    folders,
    providers: countProviders(rows),
    items: inFolder.slice(q.offset, q.offset + q.limit)
      .map(({ path, provider, archive, size, sources }) => ({ path, provider, archive, size, sources })),
  });
}

function requiredPath(arg: unknown, method: string): string {
  const relPath = typeof arg === 'string' ? arg.trim() : '';
  if (!relPath) throw new Error(`dataFiles.${method}: path is required`);
  return relPath;
}

async function extract(args: unknown[], invokeRpc: RpcInvoker): Promise<string> {
  const [path, sourceKind, providerPath, overwrite] = args;
  const relPath = requiredPath(path, 'Extract');
  const raw = await invokeRpc('assets', 'ExtractAsset',
    [relPath, '', overwrite === true, false, sourceKind ?? '', providerPath ?? '']);
  return JSON.stringify({ outputPath: parseValue<{ outputPath?: string }>(raw)?.outputPath ?? '' });
}

async function materialize(args: unknown[], invokeRpc: RpcInvoker): Promise<string> {
  const [path, sourceKind, sourcePath, overwrite] = args;
  const relPath = requiredPath(path, 'Materialize');
  // A chosen source replaces a file in the output folder only when the caller asked for that.
  const raw = await invokeRpc('assets', 'ExtractAsset',
    [relPath, '', sourceKind ? overwrite === true : true, false, sourceKind ?? '', sourcePath ?? '']);
  const res = parseValue<{
    relativePath?: string;
    outputPath?: string;
    sourceKind?: string;
    providerPath?: string;
  }>(raw);
  const archived = res?.sourceKind === 'archive';
  const providerPath = res?.providerPath ?? '';
  return JSON.stringify({
    path: normalizePath(res?.relativePath ?? relPath),
    diskPath: archived ? (res?.outputPath ?? '') : (providerPath || res?.outputPath || ''),
    archived,
    provider: baseName(providerPath),
    archive: archived ? baseName(providerPath) : '',
  });
}

export async function handleDataFilesCall(
  method: string,
  args: unknown[],
  invokeRpc: RpcInvoker,
): Promise<string> {
  if (method === 'Status') return dataStatus(invokeRpc);
  if (method === 'Refresh') {
    await invokeRpc('assets', 'ListAssets', ['all', '', 1, false, true]);
    return JSON.stringify({ ok: true });
  }
  if (method === 'Query') return dataQuery(args[0], invokeRpc);
  if (method === 'Materialize') return materialize(args, invokeRpc);
  if (method === 'Extract') return extract(args, invokeRpc);
  throw new Error(`dataFiles.${method} is not migrated to the Rust host yet.`);
}
