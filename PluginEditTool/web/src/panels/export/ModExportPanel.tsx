import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  Archive, CheckCircle2, FilePlus2, FolderOpen, FolderPlus, PackageCheck,
  RefreshCw, Trash2, X, XCircle,
} from 'lucide-react';
import {
  getAppInterop, getArchive, getBackend, getPapyrus,
  type ArchivePackOptions, type FolderFilesResult, type ModExportRequest, type ModExportResult,
} from '../../core/backend';
import { errorText } from '../../core/errors';
import {
  clearModChanges, inferChangeCategory, inferRelativeDataPath,
  markPluginSavedInLedger, recordModChange, removeModChange,
  setAllModChangesIncluded, setModChangeIncluded, useModChanges,
  type ModChangeCategory, type ModChangeEntry,
} from '../../core/modChangeLedger';
import { PackOptionsFields } from '../archive/packOptions';
import { readPackOptions } from '../archive/packOptionsModel';
import '../papyrus/PapyrusPanel.css';
import './ModExportPanel.css';

const LS = (k: string, d: string) => localStorage.getItem('modExport.' + k) ?? d;
const setLS = (k: string, v: string) => localStorage.setItem('modExport.' + k, v);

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

type LoadedPluginRow = {
  Name?: string;
  Path?: string;
  Pending?: boolean;
  Editable?: boolean;
  ReadOnly?: boolean;
};

function formatBytes(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

function stemOf(name: string): string {
  return name.replace(/\.(esp|esm|esl)$/i, '');
}

function isCompileSuccess(result: string): boolean {
  return /^RESULT: (?:success|[1-9]\d* succeeded, 0 failed)/m.test(result);
}

function scriptPexPath(relativePath: string, label: string): string {
  const m = /^scripts\\(?:source\\(?:user\\)?)?(.+)$/i.exec(relativePath.replace(/\//g, '\\'));
  return (m ? m[1] : label).replace(/\.psc$/i, '.pex');
}

async function makeStagingDir(papyrus: NonNullable<ReturnType<typeof getPapyrus>>): Promise<string> {
  const staged = await papyrus.StageDroppedFile('stage.tmp', 'AA==');
  if (!staged || staged.startsWith('ERR:')) {
    throw new Error('Could not create a temporary folder for compiled scripts: ' + (staged || 'no reply'));
  }
  return staged.replace(/[\\/][^\\/]*$/, '');
}

export default function ModExportPanel({ onClose }: { onClose: () => void }) {
  const changes = useModChanges();
  const [modName, setModName] = useState(() => LS('modName', ''));
  const [outputDir, setOutputDir] = useState(() => LS('outputDir', ''));
  const [format, setFormat] = useState<'ba2' | 'loose'>(() => (LS('format', 'ba2') === 'loose' ? 'loose' : 'ba2'));
  const [packOptions, setPackOptions] = useState<ArchivePackOptions>(() => {
    const saved = readPackOptions(k => localStorage.getItem('modExport.pack.' + k));
    return localStorage.getItem('modExport.pack.compression') === null && LS('compress', '1') === '0'
      ? { ...saved, compression: 'none' }
      : saved;
  });
  const [overwrite, setOverwrite] = useState(() => LS('overwrite', '0') === '1');
  const [autoSavePlugins, setAutoSavePlugins] = useState(true);
  const [autoCompileScripts, setAutoCompileScripts] = useState(true);
  const [includeSources, setIncludeSources] = useState(false);
  const [busy, setBusy] = useState(false);
  const [stepText, setStepText] = useState('');
  const [error, setError] = useState('');
  const [report, setReport] = useState<ModExportResult | null>(null);
  const [pluginPathMap, setPluginPathMap] = useState<Record<string, string>>({});
  const removedPluginIds = useRef(new Set<string>());

  const archive = getArchive();
  const backend = getBackend();
  const papyrus = getPapyrus();
  const unavailable = !archive || typeof archive.ExportMod !== 'function';

  useEffect(() => setLS('modName', modName), [modName]);
  useEffect(() => setLS('outputDir', outputDir), [outputDir]);
  useEffect(() => setLS('format', format), [format]);
  useEffect(() => {
    setLS('pack.shareData', packOptions.shareData ? '1' : '0');
    setLS('pack.splitMb', String(packOptions.splitMb));
    setLS('pack.compression', packOptions.compression);
  }, [packOptions]);
  useEffect(() => setLS('overwrite', overwrite ? '1' : '0'), [overwrite]);

  const syncLoadedPlugins = useCallback(async () => {
    const appInterop = getAppInterop();
    if (!appInterop) return;
    try {
      const raw = await appInterop.GetPlugins();
      const parsed = JSON.parse(raw) as LoadedPluginRow[];
      if (!Array.isArray(parsed)) {
        setError('Could not read loaded plugins: unexpected reply from the plugin list.');
        return;
      }
      const paths: Record<string, string> = {};
      let firstCustomName = '';
      for (const p of parsed) {
        const name = (p.Name ?? '').trim();
        const path = (p.Path ?? '').trim();
        if (!name) continue;
        if (path) paths[name.toLowerCase()] = path;
        const isVanilla = VANILLA_MASTERS.has(name.toLowerCase());
        const id = `plugin:${name.toLowerCase()}`;
        if (removedPluginIds.current.has(id)) continue;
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
      setPluginPathMap(paths);
      if (firstCustomName) {
        setModName(prev => (prev.trim() ? prev : firstCustomName));
      }
    } catch (e) {
      setError('Could not read loaded plugins: ' + errorText(e));
    }
  }, []);

  const removeChange = (id: string) => {
    if (id.startsWith('plugin:')) removedPluginIds.current.add(id);
    removeModChange(id);
  };

  const clearChanges = () => {
    for (const c of changes) {
      if (c.id.startsWith('plugin:')) removedPluginIds.current.add(c.id);
    }
    clearModChanges();
  };

  useEffect(() => {
    let active = true;
    void Promise.resolve().then(() => {
      if (active) void syncLoadedPlugins();
    });
    return () => { active = false; };
  }, [syncLoadedPlugins]);

  const groupedChanges = useMemo(() => {
    const map = new Map<ModChangeCategory, ModChangeEntry[]>();
    for (const c of CATEGORY_ORDER) map.set(c, []);
    for (const entry of changes) {
      map.get(entry.category)?.push(entry);
    }
    return CATEGORY_ORDER
      .map(cat => ({ category: cat, label: CATEGORY_LABELS[cat], items: map.get(cat) ?? [] }))
      .filter(g => g.items.length > 0);
  }, [changes]);

  const selectedCount = useMemo(() => changes.filter(c => c.included).length, [changes]);
  const unsavedCount = useMemo(() => changes.filter(c => c.included && c.needsSave).length, [changes]);
  const uncompiledCount = useMemo(() => changes.filter(c => c.included && c.needsCompile).length, [changes]);

  const addFile = async () => {
    if (!archive) return;
    const picked = await archive.BrowseForFile(
      'Add file to mod export',
      'Mod files (*.esp;*.esl;*.nif;*.dds;*.bgsm;*.bgem;*.hkx;*.psc;*.pex;*.fuz;*.wav;*.xwm;*.lip)|*.esp;*.esl;*.nif;*.dds;*.bgsm;*.bgem;*.hkx;*.psc;*.pex;*.fuz;*.wav;*.xwm;*.lip|All files|*.*',
    );
    if (!picked) return;
    const rel = inferRelativeDataPath(picked);
    const cat = inferChangeCategory(picked);
    const baseName = picked.replace(/\//g, '\\').split('\\').pop() ?? picked;
    recordModChange({
      category: cat,
      label: baseName,
      detail: 'Added manually',
      sourcePath: picked,
      relativePath: rel,
      pluginName: cat === 'plugin' ? baseName : undefined,
      needsCompile: picked.toLowerCase().endsWith('.psc'),
    });
    if (!modName.trim() && cat === 'plugin') setModName(stemOf(baseName));
  };

  const addFolder = async () => {
    if (!archive || typeof archive.ListFolderFiles !== 'function') return;
    const folder = await archive.BrowseForFolder('Select mod assets folder to add');
    if (!folder) return;
    try {
      const raw = await archive.ListFolderFiles(folder, '');
      const parsed = JSON.parse(raw) as FolderFilesResult;
      if (parsed.error) {
        setError(parsed.error);
        return;
      }
      const files = parsed.files ?? [];
      for (const f of files) {
        const rel = inferRelativeDataPath(f.sourcePath) || f.relativePath;
        const cat = inferChangeCategory(f.sourcePath);
        const baseName = f.sourcePath.replace(/\//g, '\\').split('\\').pop() ?? f.relativePath;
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
      setError('');
    } catch (e) {
      setError('Could not scan folder: ' + errorText(e));
    }
  };

  const browseOutput = async () => {
    if (!archive) return;
    const dir = await archive.BrowseForFolder('Choose Mod Export output folder');
    if (dir) setOutputDir(dir);
  };

  const runExport = async () => {
    if (!archive || typeof archive.ExportMod !== 'function') return;
    const trimmedName = modName.trim();
    const trimmedOut = outputDir.trim();
    if (!trimmedName) {
      setError('Enter a mod name before exporting.');
      return;
    }
    if (!trimmedOut) {
      setError('Choose an output folder before exporting.');
      return;
    }
    const chosen = changes.filter(c => c.included);
    if (chosen.length === 0) {
      setError('Select at least one tracked change or asset file to export.');
      return;
    }

    setBusy(true);
    setError('');
    setReport(null);

    try {
      if (autoSavePlugins && backend) {
        const dirtyPlugins = new Set<string>();
        for (const item of chosen) {
          if (item.needsSave && item.pluginName) dirtyPlugins.add(item.pluginName);
        }
        for (const plugin of dirtyPlugins) {
          setStepText(`Saving plugin ${plugin}…`);
          const saveMsg = await backend.SavePlugin(plugin, '');
          if (/error|fail/i.test(saveMsg)) {
            throw new Error(`Failed saving ${plugin}: ${saveMsg}`);
          }
          markPluginSavedInLedger(plugin);
        }
      }

      const plugins: ModExportRequest['plugins'] = [];
      const assets: ModExportRequest['assets'] = [];
      const seenPlugin = new Set<string>();
      let stageDir: string | undefined;

      for (const item of chosen) {
        if (item.category === 'plugin' || (item.category === 'cell' && item.pluginName)) {
          const pName = item.pluginName || item.label;
          if (!pName || seenPlugin.has(pName.toLowerCase())) continue;
          const src = item.sourcePath || pluginPathMap[pName.toLowerCase()] || '';
          if (!src) {
            throw new Error(`Cannot locate plugin file on disk for ${pName}. Save it first or add it manually.`);
          }
          seenPlugin.add(pName.toLowerCase());
          plugins.push({ name: pName, sourcePath: src });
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
          const res = await papyrus.Compile(item.sourcePath, stageDir, '', '', false, true, true, '', 'auto');
          if (!isCompileSuccess(res)) {
            throw new Error(`Papyrus compile failed for ${item.label}: ${res}`);
          }
          const pexName = scriptPexPath(item.relativePath, item.label);
          assets.push({
            sourcePath: `${stageDir}\\${pexName}`,
            relativePath: `Scripts\\${pexName}`,
          });
        }
        if (isSource && !includeSources) continue;

        if (item.sourcePath) {
          assets.push({
            sourcePath: item.sourcePath,
            relativePath: item.relativePath || inferRelativeDataPath(item.sourcePath),
          });
        }
      }

      setStepText(format === 'ba2'
        ? `Packing ${trimmedName} - Main.ba2 / Textures.ba2 via Radicle…`
        : `Exporting loose files to ${trimmedOut}…`);

      const req: ModExportRequest = {
        modName: trimmedName,
        outputDir: trimmedOut,
        format,
        compress: packOptions.compression !== 'none',
        shareData: packOptions.shareData,
        splitMb: packOptions.splitMb,
        compressionMode: packOptions.compression,
        overwrite,
        plugins,
        assets,
      };
      const raw = await archive.ExportMod(JSON.stringify(req));
      const parsed = JSON.parse(raw) as ModExportResult;
      if (parsed.error || !parsed.ok) {
        throw new Error(parsed.error || 'Mod export failed.');
      }
      setReport(parsed);
      setStepText('');
    } catch (e) {
      setError(errorText(e));
      setStepText('');
    } finally {
      setBusy(false);
    }
  };

  const openOutput = async () => {
    if (!archive || !report?.outputDir) return;
    const err = await archive.OpenFolder(report.outputDir);
    if (err) setError('Could not open output folder: ' + err);
  };

  return (
    <div className="papyrus-overlay mod-export-overlay">
      <div className="papyrus-modal glass-panel mod-export-modal">
        <div className="papyrus-header mod-export-header">
          <div className="mod-export-title-wrap">
            <span className="papyrus-title"><PackageCheck size={16} /> Export Mod</span>
            <span className="mod-export-subtitle">
              {selectedCount} of {changes.length} tracked change{changes.length === 1 ? '' : 's'} selected
              {unsavedCount > 0 ? ` · ${unsavedCount} unsaved` : ''}
              {uncompiledCount > 0 ? ` · ${uncompiledCount} script(s) to compile` : ''}
            </span>
          </div>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {unavailable && (
          <div className="papyrus-warn">
            Native Mod Export bridge not available -- run the desktop app to compile and export mods.
          </div>
        )}

        <div className="mod-export-body">
          <div className="mod-export-changes">
            <div className="mod-export-toolbar">
              <strong>Tracked Mod Changes</strong>
              <div className="mod-export-toolbar-actions">
                <button type="button" className="papyrus-copy" onClick={() => void syncLoadedPlugins()} title="Refresh dirty and editable plugins from the loaded environment">
                  <RefreshCw size={12} /> Sync plugins
                </button>
                <button type="button" className="papyrus-copy" onClick={() => void addFile()} disabled={!archive}>
                  <FilePlus2 size={12} /> Add file…
                </button>
                <button type="button" className="papyrus-copy" onClick={() => void addFolder()} disabled={!archive}>
                  <FolderPlus size={12} /> Add folder…
                </button>
                {changes.length > 0 && (
                  <>
                    <button type="button" className="papyrus-copy" onClick={() => setAllModChangesIncluded(selectedCount < changes.length)}>
                      {selectedCount < changes.length ? 'Select all' : 'Select none'}
                    </button>
                    <button type="button" className="papyrus-copy" onClick={clearChanges} title="Clear tracked change list">
                      <Trash2 size={12} /> Clear
                    </button>
                  </>
                )}
              </div>
            </div>

            <div className="mod-export-list">
              {groupedChanges.length === 0 ? (
                <div className="mod-export-empty">
                  No changes tracked yet. Edit a plugin, cell, script, mesh, or animation — or click <strong>Add file…</strong> / <strong>Add folder…</strong> to stage assets for export.
                </div>
              ) : (
                groupedChanges.map(group => (
                  <div key={group.category} className="mod-export-group">
                    <div className="mod-export-group-head">
                      <span>{group.label}</span>
                      <span className="mod-export-count">{group.items.length}</span>
                    </div>
                    {group.items.map(item => (
                      <div key={item.id} className={`mod-export-row${item.included ? '' : ' excluded'}`}>
                        <input
                          type="checkbox"
                          checked={item.included}
                          onChange={e => setModChangeIncluded(item.id, e.target.checked)}
                          aria-label={`Include ${item.label}`}
                        />
                        <div className="mod-export-row-info">
                          <div className="mod-export-row-top">
                            <span className="mod-export-row-label">{item.label}</span>
                            {item.needsSave && <span className="mod-export-badge warn">Unsaved</span>}
                            {item.needsCompile && <span className="mod-export-badge info">Needs compile</span>}
                            {!item.needsSave && !item.needsCompile && <span className="mod-export-badge ok">Ready</span>}
                          </div>
                          <div className="mod-export-row-sub">
                            {item.relativePath && item.relativePath !== item.label && (
                              <span className="mod-export-rel">{item.relativePath}</span>
                            )}
                            {item.detail && <span className="mod-export-detail">{item.detail}</span>}
                          </div>
                        </div>
                        <button
                          type="button"
                          className="mod-export-remove"
                          onClick={() => removeChange(item.id)}
                          title="Remove from export list"
                        >
                          <X size={12} />
                        </button>
                      </div>
                    ))}
                  </div>
                ))
              )}
            </div>
          </div>

          <div className="mod-export-config">
            <label className="mod-export-field">
              <span>Mod name</span>
              <input
                value={modName}
                onChange={e => setModName(e.target.value)}
                placeholder="e.g. MyAwesomeMod"
              />
            </label>

            <label className="mod-export-field">
              <span>Output folder</span>
              <div className="mod-export-path-row">
                <input
                  value={outputDir}
                  onChange={e => setOutputDir(e.target.value)}
                  placeholder="Choose folder for exported mod…"
                />
                <button type="button" className="papyrus-copy" onClick={() => void browseOutput()} disabled={!archive}>
                  <FolderOpen size={13} /> Browse
                </button>
              </div>
            </label>

            <div className="mod-export-field">
              <span>Package format</span>
              <div className="mod-export-format-grid" role="radiogroup" aria-label="Export format">
                <button
                  type="button"
                  role="radio"
                  aria-checked={format === 'ba2'}
                  className={`mod-export-format-card${format === 'ba2' ? ' active' : ''}`}
                  onClick={() => setFormat('ba2')}
                >
                  <Archive size={16} />
                  <strong>BA2 Archives</strong>
                  <span>Native Radicle Main.ba2 + Textures.ba2 (no Archive2.exe needed)</span>
                </button>
                <button
                  type="button"
                  role="radio"
                  aria-checked={format === 'loose'}
                  className={`mod-export-format-card${format === 'loose' ? ' active' : ''}`}
                  onClick={() => setFormat('loose')}
                >
                  <FolderOpen size={16} />
                  <strong>Loose Files</strong>
                  <span>Standard Fallout 4 Data/ folder layout for MO2 / Vortex</span>
                </button>
              </div>
            </div>

            <div className="mod-export-options">
              {format === 'ba2' && (
                <PackOptionsFields value={packOptions} onChange={setPackOptions} disabled={busy} />
              )}
              <label className="mod-export-check">
                <input type="checkbox" checked={autoSavePlugins} onChange={e => setAutoSavePlugins(e.target.checked)} />
                <span>Save unsaved plugins before export</span>
              </label>
              <label className="mod-export-check">
                <input type="checkbox" checked={autoCompileScripts} onChange={e => setAutoCompileScripts(e.target.checked)} />
                <span>Compile modified .psc Papyrus scripts before export</span>
              </label>
              <label className="mod-export-check">
                <input type="checkbox" checked={includeSources} onChange={e => setIncludeSources(e.target.checked)} />
                <span>Include .psc sources in the export</span>
              </label>
              <label className="mod-export-check">
                <input type="checkbox" checked={overwrite} onChange={e => setOverwrite(e.target.checked)} />
                <span>Overwrite existing files in output folder</span>
              </label>
            </div>

            <button
              type="button"
              className="papyrus-run mod-export-run"
              onClick={() => void runExport()}
              disabled={busy || unavailable || selectedCount === 0 || !modName.trim() || !outputDir.trim()}
            >
              <PackageCheck size={15} /> {busy ? (stepText || 'Exporting…') : 'Compile & Export Mod'}
            </button>

            {error && (
              <div className="mod-export-status error">
                <XCircle size={14} /> <span>{error}</span>
              </div>
            )}

            {report && (
              <div className="mod-export-status ok">
                <div className="mod-export-status-head">
                  <CheckCircle2 size={15} />
                  <strong>Exported {report.modName} ({report.format === 'ba2' ? 'BA2 Archives' : 'Loose Files'})</strong>
                  <button type="button" className="papyrus-copy" onClick={() => void openOutput()}>
                    <FolderOpen size={12} /> Open folder
                  </button>
                </div>
                <div className="mod-export-summary">
                  <span>Plugins: {report.pluginCount ?? 0}</span>
                  {report.format === 'ba2' ? (
                    <>
                      <span>Main BA2 entries: {report.mainArchiveCount ?? 0}</span>
                      <span>Texture BA2 entries: {report.textureArchiveCount ?? 0}</span>
                    </>
                  ) : (
                    <span>Loose files: {report.looseFileCount ?? 0}</span>
                  )}
                  <span>Total: {formatBytes(report.totalBytes ?? 0)}</span>
                  {(report.sharedBytes ?? 0) > 0 && <span>Shared data saved: {formatBytes(report.sharedBytes ?? 0)}</span>}
                </div>
                {report.writtenFiles && report.writtenFiles.length > 0 && (
                  <ul className="mod-export-written">
                    {report.writtenFiles.slice(0, 12).map(w => (
                      <li key={w.path}>
                        <span>{w.path}</span>
                        <span>{formatBytes(w.bytes)}</span>
                      </li>
                    ))}
                  </ul>
                )}
              </div>
            )}
          </div>
        </div>
      </div>
    </div>
  );
}
