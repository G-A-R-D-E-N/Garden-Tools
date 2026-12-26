import type {
  FolderFilesResult, ModExportRequest, getBackend, getPapyrus,
} from '../../core/backend';
import {
  inferChangeCategory, inferRelativeDataPath, markPluginSavedInLedger, recordModChange,
  type ModChangeCategory, type ModChangeEntry,
} from '../../core/modChangeLedger';
import { saveFailureText } from '../../core/errors';

type Papyrus = NonNullable<ReturnType<typeof getPapyrus>>;
type Backend = NonNullable<ReturnType<typeof getBackend>>;
type ExportPlugin = ModExportRequest['plugins'][number];
type ExportAsset = ModExportRequest['assets'][number];

const VANILLA_MASTERS = new Set([
  'fallout4.esm',
  'dlcrobot.esm',
  'dlcworkshop01.esm',
  'dlccoast.esm',
  'dlcworkshop02.esm',
  'dlcworkshop03.esm',
  'dlcnukaworld.esm',
]);

const CATEGORY_LABELS: Record<ModChangeCategory, string> = {
  plugin: 'Plugins & Records',
  cell: 'Cell & Worldspace Edits',
  script: 'Papyrus Scripts',
  animation: 'Animations (HKX)',
  mesh: 'Meshes (NIF / LOD)',
  material: 'Materials (BGSM / BGEM)',
  texture: 'Textures (DDS)',
  audio: 'Audio & Voice',
  other: 'Other Assets',
};

const CATEGORY_ORDER: ModChangeCategory[] = [
  'plugin', 'cell', 'script', 'animation', 'mesh', 'material', 'texture', 'audio', 'other',
];

export type LoadedPluginRow = {
  Name?: string;
  Path?: string;
  Pending?: boolean;
  Editable?: boolean;
  ReadOnly?: boolean;
};

export type ChangeGroup = { category: ModChangeCategory; label: string; items: ModChangeEntry[] };

export function formatBytes(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

function stemOf(name: string): string {
  return name.replace(/\.(esp|esm|esl)$/i, '');
}

function baseNameOf(path: string): string | undefined {
  return path.replace(/\//g, '\\').split('\\').pop();
}

function isCompileSuccess(result: string): boolean {
  return /^RESULT: (?:success|[1-9]\d* succeeded, 0 failed)/m.test(result);
}

function scriptPexPath(relativePath: string, label: string): string {
  const m = /^scripts\\(?:source\\(?:user\\)?)?(.+)$/i.exec(relativePath.replace(/\//g, '\\'));
  return (m ? m[1] : label).replace(/\.psc$/i, '.pex');
}

async function makeStagingDir(papyrus: Papyrus): Promise<string> {
  const staged = await papyrus.StageDroppedFile('stage.tmp', 'AA==');
  if (!staged || staged.startsWith('ERR:')) {
    throw new Error('Could not create a temporary folder for compiled scripts: ' + (staged || 'no reply'));
  }
  return staged.replace(/[\\/][^\\/]*$/, '');
}

export function groupChanges(changes: readonly ModChangeEntry[]): ChangeGroup[] {
  const map = new Map<ModChangeCategory, ModChangeEntry[]>();
  for (const c of CATEGORY_ORDER) map.set(c, []);
  for (const entry of changes) {
    map.get(entry.category)?.push(entry);
  }
  return CATEGORY_ORDER
    .map(cat => ({ category: cat, label: CATEGORY_LABELS[cat], items: map.get(cat) ?? [] }))
    .filter(g => g.items.length > 0);
}

export function recordLoadedPlugins(rows: LoadedPluginRow[], removed: ReadonlySet<string>) {
  const paths: Record<string, string> = {};
  let firstCustomName = '';
  for (const p of rows) {
    const name = (p.Name ?? '').trim();
    const path = (p.Path ?? '').trim();
    if (!name) continue;
    if (path) paths[name.toLowerCase()] = path;
    const isVanilla = VANILLA_MASTERS.has(name.toLowerCase());
    const id = `plugin:${name.toLowerCase()}`;
    if (removed.has(id)) continue;
    if (p.Pending || (!isVanilla && !p.ReadOnly)) {
      if (!firstCustomName) firstCustomName = stemOf(name);
      recordModChange({
        id,
        category: 'plugin',
        label: name,
        detail: p.Pending ? 'Unsaved record/cell edits in memory' : 'Editable mod plugin',
        sourcePath: path,
        relativePath: name,
        pluginName: name,
        needsSave: Boolean(p.Pending),
      });
    }
  }
  return { paths, firstCustomName };
}

export function recordPickedFile(picked: string): string {
  const rel = inferRelativeDataPath(picked);
  const cat = inferChangeCategory(picked);
  const baseName = baseNameOf(picked) ?? picked;
  recordModChange({
    category: cat,
    label: baseName,
    detail: 'Added manually',
    sourcePath: picked,
    relativePath: rel,
    pluginName: cat === 'plugin' ? baseName : undefined,
    needsCompile: picked.toLowerCase().endsWith('.psc'),
  });
  return cat === 'plugin' ? stemOf(baseName) : '';
}

export function recordFolderFiles(files: NonNullable<FolderFilesResult['files']>): void {
  for (const f of files) {
    const rel = inferRelativeDataPath(f.sourcePath) || f.relativePath;
    const cat = inferChangeCategory(f.sourcePath);
    const baseName = baseNameOf(f.sourcePath) ?? f.relativePath;
    recordModChange({
      category: cat,
      label: baseName,
      detail: 'Added from folder',
      sourcePath: f.sourcePath,
      relativePath: rel,
      pluginName: cat === 'plugin' ? baseName : undefined,
      needsCompile: f.sourcePath.toLowerCase().endsWith('.psc'),
    });
  }
}

export function exportProblem(modName: string, outputDir: string, chosenCount: number): string {
  if (!modName) return 'Enter a mod name before exporting.';
  if (!outputDir) return 'Choose an output folder before exporting.';
  if (chosenCount === 0) return 'Select at least one tracked change or asset file to export.';
  return '';
}

export async function saveDirtyPlugins(
  backend: Backend,
  chosen: readonly ModChangeEntry[],
  setStepText: (text: string) => void,
): Promise<void> {
  const dirtyPlugins = new Set<string>();
  for (const item of chosen) {
    if (item.needsSave && item.pluginName) dirtyPlugins.add(item.pluginName);
  }
  for (const plugin of dirtyPlugins) {
    setStepText(`Saving plugin ${plugin}…`);
    const saveMsg = await backend.SavePlugin(plugin, '');
    if (saveFailureText(saveMsg)) {
      throw new Error(`Failed saving ${plugin}: ${saveMsg}`);
    }
    markPluginSavedInLedger(plugin);
  }
}

function pluginInput(
  item: ModChangeEntry,
  pluginPathMap: Record<string, string>,
  seen: Set<string>,
): ExportPlugin | null {
  const pName = item.pluginName || item.label;
  if (!pName || seen.has(pName.toLowerCase())) return null;
  const src = item.sourcePath || pluginPathMap[pName.toLowerCase()] || '';
  if (!src) {
    throw new Error(`Cannot locate plugin file on disk for ${pName}. Save it first or add it manually.`);
  }
  seen.add(pName.toLowerCase());
  return { name: pName, sourcePath: src };
}

async function compileScript(papyrus: Papyrus, item: ModChangeEntry, stageDir: string): Promise<ExportAsset> {
  const res = await papyrus.Compile(item.sourcePath, stageDir, '', '', false, true, true, '', 'auto');
  if (!isCompileSuccess(res)) {
    throw new Error(`Papyrus compile failed for ${item.label}: ${res}`);
  }
  const pexName = scriptPexPath(item.relativePath, item.label);
  return {
    sourcePath: `${stageDir}\\${pexName}`,
    relativePath: `Scripts\\${pexName}`,
  };
}

export async function collectExportInputs(
  chosen: readonly ModChangeEntry[],
  options: {
    pluginPathMap: Record<string, string>;
    autoCompileScripts: boolean;
    includeSources: boolean;
    papyrus: ReturnType<typeof getPapyrus>;
  },
  setStepText: (text: string) => void,
): Promise<{ plugins: ExportPlugin[]; assets: ExportAsset[] }> {
  const { pluginPathMap, autoCompileScripts, includeSources, papyrus } = options;
  const plugins: ExportPlugin[] = [];
  const assets: ExportAsset[] = [];
  const seenPlugin = new Set<string>();
  let stageDir: string | undefined;

  for (const item of chosen) {
    if (item.category === 'plugin' || (item.category === 'cell' && item.pluginName)) {
      const plugin = pluginInput(item, pluginPathMap, seenPlugin);
      if (plugin) plugins.push(plugin);
      continue;
    }

    const isSource = item.sourcePath.toLowerCase().endsWith('.psc');
    const compile = isSource && autoCompileScripts && Boolean(papyrus);
    if (isSource && !compile && !includeSources) {
      throw new Error(`${item.label} has nothing to export: enable compiling, tick "Include .psc sources", or remove it.`);
    }
    if (compile && papyrus) {
      setStepText(`Compiling ${item.label}…`);
      stageDir ??= await makeStagingDir(papyrus);
      assets.push(await compileScript(papyrus, item, stageDir));
    }
    if (isSource && !includeSources) continue;

    if (item.sourcePath) {
      assets.push({
        sourcePath: item.sourcePath,
        relativePath: item.relativePath || inferRelativeDataPath(item.sourcePath),
      });
    }
  }
  return { plugins, assets };
}
