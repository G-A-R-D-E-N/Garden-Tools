import { useRef, useState } from 'react';
import { PackageSearch, X } from 'lucide-react';
import {
  getArchive, getAssetPipeline, type AssetCollectReport, type AssetOptimizeReport,
} from '../../core/backend';
import '../papyrus/PapyrusPanel.css';

const ROW_LIMIT = 200;

type Mode = 'collect' | 'optimize';

function message(e: unknown): string {
  return e instanceof Error ? e.message : String(e);
}

function PathField({ label, value, onChange, browse }: {
  label: string;
  value: string;
  onChange: (value: string) => void;
  browse: () => void;
}) {
  return (
    <label style={{ display: 'flex', gap: 6, alignItems: 'center', margin: '4px 0' }}>
      <span style={{ minWidth: 110 }}>{label}</span>
      <input style={{ flex: 1 }} value={value} onChange={e => onChange(e.target.value)} aria-label={label} />
      <button type="button" onClick={browse}>Browse</button>
    </label>
  );
}

function CollectResult({ report }: { report: AssetCollectReport }) {
  return (
    <div>
      <p>
        {report.referenced} referenced, {report.discovered} found through meshes and materials,
        {' '}{report.scripts} script(s), {report.voiceFiles} voice file(s):
        {' '}{report.packable} packable, {report.missing} missing, {report.archive} in archives,
        {' '}{report.unpackable} unpackable, {report.outsidePluginFolder} outside the plugin folder.
      </p>
      <p>
        {report.mainArchive.name}: {report.mainArchive.entries} file(s). {report.textureArchive.name}:
        {' '}{report.textureArchive.entries} file(s).
      </p>
      {report.note && <p className="papyrus-warn">{report.note}</p>}
      {report.exported && <p>Packed: {(report.export?.writtenFiles ?? []).map(file => file.path).join(', ')}</p>}
      {report.exportSkipped && <p className="papyrus-warn">{report.exportSkipped}</p>}
      {report.warnings.map(warning => <p key={warning} className="papyrus-warn">{warning}</p>)}
      {report.missingAssets.length > 0 && <h4>Missing</h4>}
      <ul>
        {report.missingAssets.map(row => (
          <li key={row.path}>{row.path}{row.recordCount > 0 ? ` (${row.recordCount} record(s): ${row.records.join(', ')})` : ' (found through a mesh or material)'}</li>
        ))}
      </ul>
      {report.unpackableAssets.length > 0 && <h4>Cannot be packed</h4>}
      <ul>{report.unpackableAssets.map(row => <li key={row.path}>{row.path}: {row.reason}</li>)}</ul>
      {report.outsideAssets.length > 0 && <h4>Loose files from other folders (not packed)</h4>}
      <ul>{report.outsideAssets.map(row => <li key={row.path}>{row.path}</li>)}</ul>
      {report.truncated && <p>More rows exist than are shown.</p>}
    </div>
  );
}

function OptimizeResult({ report }: { report: AssetOptimizeReport }) {
  return (
    <div>
      <p>
        {report.nifFiles} NIF and {report.ddsFiles} DDS file(s): {report.fixed} repaired, {report.generatedMips} mip
        chain(s) generated, {report.converted} compressed, {report.needsMips} need mips, {report.failed} failed,
        {' '}{report.written} written.
      </p>
      <ul>
        {report.items.map(row => (
          <li key={row.path}>{row.path}: {row.action}{row.detail ? ` (${row.detail})` : ''}{row.checks.length ? ` [${row.checks.join(', ')}]` : ''}</li>
        ))}
      </ul>
      {report.truncated && <p>More rows exist than are shown.</p>}
      {(report.warnings ?? []).map(warning => <p key={warning} className="papyrus-warn">{warning}</p>)}
    </div>
  );
}

function readyToRun(mode: Mode, plugin: string, inputDir: string, outputDir: string): boolean {
  return mode === 'collect' ? plugin.trim() !== '' : inputDir.trim() !== '' && outputDir.trim() !== '';
}

function dryRanFirst(mode: Mode, collect: AssetCollectReport | null, optimize: AssetOptimizeReport | null): boolean {
  return mode === 'collect' ? collect !== null && !collect.applied : optimize !== null && !optimize.applied;
}

function PipelineResults({ mode, error, collect, optimize }: {
  mode: Mode;
  error: string;
  collect: AssetCollectReport | null;
  optimize: AssetOptimizeReport | null;
}) {
  return (
    <>
      {error && <div className="papyrus-warn">{error}</div>}
      {mode === 'collect' && collect && <CollectResult report={collect} />}
      {mode === 'optimize' && optimize && <OptimizeResult report={optimize} />}
    </>
  );
}

export default function AssetPipelinePanel({ onClose }: { onClose: () => void }) {
  const [mode, setMode] = useState<Mode>('collect');
  const [plugin, setPlugin] = useState('');
  const [modName, setModName] = useState('');
  const [includeOther, setIncludeOther] = useState(false);
  const [outputDir, setOutputDir] = useState('');
  const [inputDir, setInputDir] = useState('');
  const [nif, setNif] = useState(true);
  const [dds, setDds] = useState(true);
  const [compress, setCompress] = useState(false);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [collect, setCollect] = useState<AssetCollectReport | null>(null);
  const [optimize, setOptimize] = useState<AssetOptimizeReport | null>(null);

  const generation = useRef(0);
  const edit = <T,>(set: (value: T) => void) => (value: T) => {
    generation.current += 1;
    set(value);
    setCollect(null);
    setOptimize(null);
  };
  const bridge = getAssetPipeline();
  const host = typeof bridge?.CollectPlugin === 'function' ? bridge : undefined;
  const folders = getArchive();
  const browse = async (set: (value: string) => void) => {
    const picked = await folders?.BrowseForFolder('Choose a folder');
    if (picked) set(picked);
  };

  const run = async (apply: boolean) => {
    if (!host) return;
    const started = generation.current;
    const current = () => apply || generation.current === started;
    setBusy(true);
    setError('');
    try {
      if (mode === 'collect') {
        const report = await host.CollectPlugin(plugin.trim(), outputDir.trim(), modName.trim(), apply, includeOther, ROW_LIMIT);
        if (current()) setCollect(report);
      } else {
        const report = await host.OptimizeFolder(inputDir.trim(), outputDir.trim(), nif, dds, apply, ROW_LIMIT, compress);
        if (current()) setOptimize(report);
      }
    } catch (e) {
      if (current()) setError((apply ? 'Apply failed: ' : 'Dry run failed: ') + message(e));
    } finally {
      setBusy(false);
    }
  };

  const ready = readyToRun(mode, plugin, inputDir, outputDir);
  const dryRan = dryRanFirst(mode, collect, optimize);

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><PackageSearch size={16} /> Asset pipeline</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>
        {!bridge && <div className="papyrus-warn">Asset pipeline bridge not available -- run the desktop app (not the browser dev server).</div>}
        {bridge && !host && <div className="papyrus-warn">The asset pipeline is not available in this host yet.</div>}
        <div style={{ display: 'flex', gap: 6, margin: '6px 0' }}>
          <button type="button" aria-pressed={mode === 'collect'} onClick={() => setMode('collect')}>Collect plugin assets</button>
          <button type="button" aria-pressed={mode === 'optimize'} onClick={() => setMode('optimize')}>Optimize folder</button>
        </div>
        {mode === 'collect' ? (
          <div>
            <label style={{ display: 'flex', gap: 6, margin: '4px 0' }}>
              <span style={{ minWidth: 110 }}>Plugin</span>
              <input style={{ flex: 1 }} value={plugin} onChange={e => edit(setPlugin)(e.target.value)} aria-label="Plugin" placeholder="MyMod.esp" />
            </label>
            <label style={{ display: 'flex', gap: 6, margin: '4px 0' }}>
              <span style={{ minWidth: 110 }}>Archive name</span>
              <input style={{ flex: 1 }} value={modName} onChange={e => edit(setModName)(e.target.value)} aria-label="Archive name" placeholder="defaults to the plugin name" />
            </label>
            <label>
              <input type="checkbox" checked={includeOther} onChange={e => edit(setIncludeOther)(e.target.checked)} />
              {' '}Also pack loose files from other mod folders
            </label>
            <PathField label="Output folder" value={outputDir} onChange={edit(setOutputDir)} browse={() => browse(edit(setOutputDir))} />
          </div>
        ) : (
          <div>
            <PathField label="Input folder" value={inputDir} onChange={edit(setInputDir)} browse={() => browse(edit(setInputDir))} />
            <PathField label="Output folder" value={outputDir} onChange={edit(setOutputDir)} browse={() => browse(edit(setOutputDir))} />
            <label><input type="checkbox" checked={nif} onChange={e => edit(setNif)(e.target.checked)} /> NIF lint and repair</label>
            {' '}
            <label><input type="checkbox" checked={dds} onChange={e => edit(setDds)(e.target.checked)} /> DDS mip chains</label>
            {' '}
            <label>
              <input type="checkbox" checked={compress} disabled={!dds} onChange={e => edit(setCompress)(e.target.checked)} />
              {' '}Compress uncompressed textures
            </label>
          </div>
        )}
        <div style={{ display: 'flex', gap: 6, margin: '8px 0' }}>
          <button className="papyrus-run" onClick={() => run(false)} disabled={busy || !host || !ready}>Dry run</button>
          <button
            className="papyrus-run"
            onClick={() => run(true)}
            disabled={busy || !host || !ready || !dryRan || outputDir.trim() === ''}
            title="Writes only to the output folder; run a dry run first"
          >
            {mode === 'collect' ? 'Pack' : 'Apply'}
          </button>
        </div>
        <PipelineResults mode={mode} error={error} collect={collect} optimize={optimize} />
      </div>
    </div>
  );
}
