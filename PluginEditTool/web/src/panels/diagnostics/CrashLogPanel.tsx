import { useRef, useState } from 'react';
import { AlertTriangle, Bug, Copy, X, XCircle } from 'lucide-react';
import {
  getDiagnostics, getNif, type CrashAnalysis, type CrashAsset, type CrashFinding, type CrashFormId, type CrashObjectRef,
} from '../../core/backend';
import { meshAssetPath } from '../../assetBrowser/sources/assetSources';
import '../papyrus/PapyrusPanel.css';
import './CrashLogPanel.css';

const LS_PATH = 'crashlog.path';

interface Props {
  onClose: () => void;
  onOpenRecord?: (formKey: string, plugin: string) => void;
  onOpenMesh?: (nifPath: string) => void;
}

const STATUS_TEXT: Record<CrashFormId['status'], string> = {
  resolved: 'in the load order',
  slotNotInLog: 'plugin slot not in the log',
  pluginNotLoaded: 'plugin not loaded now',
  recordMissing: 'record missing now',
};

const KIND_TEXT: Record<CrashAnalysis['modules'][number]['kind'], string> = {
  game: 'game',
  f4sePlugin: 'F4SE plugin',
  system: 'system',
  graphicsWrapper: 'graphics wrapper in the game folder',
  other: 'other',
};

function objectText(object: CrashObjectRef): string {
  const parts = [object.section, object.location, object.type, object.name].filter(Boolean).join(' ');
  const file = object.file ? ` in ${object.file}` : '';
  const modified = object.modifiedBy && object.modifiedBy.length > 0 ? `, modified by ${object.modifiedBy.join(', ')}` : '';
  return parts + file + modified;
}

function objectTitle(object: CrashObjectRef): string {
  const lines = [`line ${object.line}`];
  if (object.flags) lines.push(`flags ${object.flags}`);
  if (object.scripts && object.scripts.length > 0) lines.push(`scripts: ${object.scripts.join(', ')}`);
  return lines.join('\n');
}

function Where({ objects }: { objects: CrashObjectRef[] }) {
  if (objects.length === 0) return null;
  const first = objects[0];
  return <span className="crashlog-where" title={objectTitle(first)}>{objectText(first)}{objects.length > 1 ? ` (+${objects.length - 1})` : ''}</span>;
}

function findingLines(title: string, list: CrashFinding[]): string[] {
  if (list.length === 0) return [`${title}: none`];
  return [`${title}:`, ...list.map(item => `  [${item.severity}] ${item.title}: ${item.subject}`)];
}

function reportText(result: CrashAnalysis): string {
  const lines: string[] = [];
  lines.push(`Crash log: ${result.logger || 'unknown logger'} ${result.loggerVersion}`.trim() + (result.gameVersion ? ` (game ${result.gameVersion})` : ''));
  lines.push(`Exception: ${result.exception || 'none found'}${result.accessDetail ? ` (${result.accessDetail})` : ''}`);
  lines.push(`At: ${result.crashAddress || '?'} in ${result.crashModule || 'unknown module'}${result.crashOffset ? `+${result.crashOffset}` : ''}`);
  const system = result.system;
  if (system && (system.os || system.cpu || system.gpus.length > 0 || system.memory)) {
    lines.push(`System: ${[system.os, system.cpu, ...system.gpus, system.memory ? `memory ${system.memory}` : ''].filter(Boolean).join(' | ')}`);
  }
  for (const warning of result.warnings) lines.push(`Note: ${warning}`);
  lines.push('');
  lines.push(...findingLines('Known crash signatures (likely causes, not proof)', result.signatures ?? []));
  lines.push(...findingLines('Suspects', result.findings));
  lines.push('');
  lines.push('Call stack:');
  if (result.callStack.length === 0) lines.push('  none');
  for (const frame of result.callStack) lines.push(`  [${frame.index}] ${frame.text}`);
  lines.push('Records:');
  if (result.formIds.length === 0) lines.push('  none');
  for (const id of result.formIds) {
    const key = id.formKey || id.raw.toString(16).toUpperCase().padStart(8, '0');
    lines.push(`  ${key} ${id.signature} ${id.editorId} - ${STATUS_TEXT[id.status]}`.replace(/ +/g, ' '));
  }
  lines.push('Meshes and textures:');
  if (result.assets.length === 0) lines.push('  none');
  for (const asset of result.assets) lines.push(`  ${asset.path} (${asset.status})`);
  lines.push(`F4SE plugins (${result.f4sePlugins.length}): ${result.f4sePlugins.map(dll => `${dll.name} ${dll.version}`.trim()).join(', ') || 'none'}`);
  lines.push(`Plugins in the log (${result.logPlugins.length}): ${result.logPlugins.map(plugin => `[${plugin.slot}] ${plugin.name}`).join(', ') || 'none'}`);
  const diff = result.pluginDiff;
  if (diff.missingNow.length > 0) lines.push(`In the log, not loaded now: ${diff.missingNow.join(', ')}`);
  if (diff.addedSince.length > 0) lines.push(`Loaded now, not in the log: ${diff.addedSince.join(', ')}`);
  if (diff.reordered.length > 0) lines.push(`Moved: ${diff.reordered.join(', ')}`);
  return lines.join('\n');
}

function FindingRow({ finding }: { finding: CrashFinding }) {
  return (
    <div className={`crashlog-finding crashlog-sev-${finding.severity}`}>
      <div className="crashlog-finding-title"><AlertTriangle size={13} /> {finding.title}: <b>{finding.subject}</b></div>
      <div className="crashlog-hint">{finding.explanation}</div>
    </div>
  );
}

function isMesh(asset: CrashAsset): boolean {
  return /\.nif$/i.test(asset.path);
}

export default function CrashLogPanel({ onClose, onOpenRecord, onOpenMesh }: Props) {
  const [path, setPath] = useState(() => localStorage.getItem(LS_PATH) ?? '');
  const [text, setText] = useState('');
  const [result, setResult] = useState<CrashAnalysis | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [copyStatus, setCopyStatus] = useState('');

  const host = getDiagnostics();

  const copyReport = async () => {
    if (!result) return;
    try {
      const clipboard = typeof navigator === 'undefined' ? undefined : navigator.clipboard;
      if (!clipboard || typeof clipboard.writeText !== 'function') throw new Error('the clipboard is not available');
      await clipboard.writeText(reportText(result));
      setCopyStatus('Copied the report.');
    } catch (e) {
      setCopyStatus('Copy failed: ' + (e instanceof Error ? e.message : String(e)));
    }
  };

  const running = useRef(false);
  const hasInput = path.trim() !== '' || text.trim() !== '';

  const analyze = async () => {
    if (!host || running.current || !hasInput) return;
    running.current = true;
    setBusy(true);
    setError('');
    setCopyStatus('');
    localStorage.setItem(LS_PATH, path);
    try {
      setResult(await host.AnalyzeCrashLog(path.trim(), text));
    } catch (e) {
      setResult(null);
      setError('Analysis failed: ' + (e instanceof Error ? e.message : String(e)));
    } finally {
      running.current = false;
      setBusy(false);
    }
  };

  const openMesh = async (asset: CrashAsset) => {
    const nif = getNif();
    if (!nif?.ResolveAsset || !onOpenMesh) return;
    setError('');
    try {
      const row = JSON.parse(await nif.ResolveAsset(meshAssetPath(asset.path), true, 1)) as { ExtractedTo?: string };
      if (row.ExtractedTo) onOpenMesh(row.ExtractedTo);
      else setError(`${asset.path} is not in the loaded data folders or archives.`);
    } catch (e) {
      setError('Could not open the mesh: ' + (e instanceof Error ? e.message : String(e)));
    }
  };

  const records = result?.formIds ?? [];
  const meshes = (result?.assets ?? []).filter(isMesh);
  const textures = (result?.assets ?? []).filter(asset => !isMesh(asset));
  const diff = result?.pluginDiff;
  const signatures = result?.signatures ?? [];
  const system = result?.system;
  const logModules = result?.logModules ?? [];

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel crashlog-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Bug size={16} /> Crash log</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {!host && <div className="papyrus-warn">Diagnostics bridge not available -- run the desktop app (not the browser dev server).</div>}

        <div className="crashlog-toolbar">
          <input className="crashlog-path" value={path} onChange={e => setPath(e.target.value)}
                 placeholder="Path to a Buffout 4 or Crash Logger .log file, or paste the text below…"
                 onKeyDown={e => { if (e.key === 'Enter') void analyze(); }} />
          <button className="papyrus-run" onClick={() => void analyze()} disabled={busy || !host || !hasInput}>
            {busy ? 'Reading…' : 'Analyze'}
          </button>
        </div>
        <div className="crashlog-file">
          <label>Open a log file: <input type="file" accept=".log,.txt" aria-label="Open log file"
            onChange={e => {
              const file = e.target.files?.[0];
              if (file) void file.text().then(setText).catch(err => setError('Could not read the file: ' + String(err)));
            }} /></label>
        </div>
        <textarea className="crashlog-text" value={text} onChange={e => setText(e.target.value)}
                  placeholder="Paste the log text here (used instead of the path when filled in)" rows={4} />

        <div className="crashlog-body">
          {error && <div className="papyrus-banner error"><XCircle size={15} /><span className="papyrus-banner-text">{error}</span></div>}
          {!result && !error && <div className="crashlog-empty">{busy ? 'Reading the log…' : 'Open a crash log to see what it points at in this load order.'}</div>}

          {result && (
            <>
              {!result.recognized && (
                <div className="papyrus-warn">This does not look like a Buffout 4 or Crash Logger log; what could be read is shown below.</div>
              )}
              <div className="crashlog-summary">
                <div><b>{result.logger || 'Unknown logger'}</b> {result.loggerVersion} {result.gameVersion && <span>(game {result.gameVersion})</span>}</div>
                <div className="crashlog-exception">{result.exception || 'No exception line'} {result.accessDetail}</div>
                <div>at <code>{result.crashAddress || '?'}</code> in <b>{result.crashModule || 'unknown module'}</b> {result.crashOffset && <code>+{result.crashOffset}</code>}</div>
              </div>
              <div className="crashlog-actions">
                <button className="papyrus-run" onClick={() => void copyReport()}><Copy size={13} /> Copy report</button>
                {copyStatus && <span className="crashlog-hint" role="status">{copyStatus}</span>}
              </div>
              {result.warnings.map(warning => <div key={warning} className="crashlog-hint">{warning}</div>)}

              <div className="crashlog-section">
                <div className="crashlog-head">Known crash signatures ({signatures.length})</div>
                {signatures.length === 0 && <div className="crashlog-hint">No known crash signature matched this log.</div>}
                {signatures.length > 0 && <div className="crashlog-hint">These point at likely causes; none of them is proof on its own.</div>}
                {signatures.map((finding, index) => <FindingRow key={finding.heuristic + index} finding={finding} />)}
              </div>

              <div className="crashlog-section">
                <div className="crashlog-head">Suspects ({result.findings.length})</div>
                {result.findings.length === 0 && <div className="crashlog-hint">Nothing in the log matched a known pattern.</div>}
                {result.findings.map((finding, index) => <FindingRow key={finding.heuristic + finding.subject + index} finding={finding} />)}
              </div>

              <div className="crashlog-section">
                <div className="crashlog-head">Modules in the call stack</div>
                {result.modules.map(suspect => (
                  <div key={suspect.name} className="crashlog-row">
                    <b>{suspect.name}</b> <span className="crashlog-tag">{KIND_TEXT[suspect.kind] ?? suspect.kind}</span>
                    {suspect.crashModule && <span className="crashlog-tag crashlog-tag-bad">crash module</span>}
                    <span className="crashlog-where">{suspect.frames} frames</span>
                  </div>
                ))}
              </div>

              <div className="crashlog-section">
                <div className="crashlog-head">Records ({records.length})</div>
                {records.length === 0 && <div className="crashlog-hint">No FormIDs in the dump.</div>}
                {records.map(id => (
                  <div key={id.raw} className="crashlog-row">
                    {id.status === 'resolved' && onOpenRecord ? (
                      <button className="crashlog-link" onClick={() => onOpenRecord(id.formKey, id.winnerPlugin)}>{id.formKey}</button>
                    ) : (
                      <code>{id.formKey || id.raw.toString(16).toUpperCase().padStart(8, '0')}</code>
                    )}
                    {id.signature && <span className="crashlog-tag">{id.signature}</span>}
                    {id.editorId && <span>{id.editorId}</span>}
                    {id.deleted && <span className="crashlog-tag crashlog-tag-bad">deleted</span>}
                    <span className="crashlog-where">{STATUS_TEXT[id.status]}{id.status === 'resolved' && id.overrideCount > 0 ? `, ${id.overrideCount} overrides, wins: ${id.winnerPlugin}` : ''}</span>
                    <Where objects={id.objects} />
                  </div>
                ))}
              </div>

              <div className="crashlog-section">
                <div className="crashlog-head">Meshes and textures ({result.assets.length})</div>
                {result.assets.length > 0 && !result.assetsChecked && (
                  <div className="crashlog-hint">The data folders are not loaded, so these paths were not checked.</div>
                )}
                {meshes.map(asset => (
                  <div key={asset.path} className="crashlog-row">
                    {asset.status === 'resolved' && onOpenMesh ? (
                      <button className="crashlog-link" onClick={() => void openMesh(asset)}>{asset.path}</button>
                    ) : (
                      <code>{asset.path}</code>
                    )}
                    <span className={`crashlog-tag ${asset.status === 'missing' ? 'crashlog-tag-bad' : ''}`}>{asset.status}</span>
                    <Where objects={asset.objects} />
                  </div>
                ))}
                {textures.map(asset => (
                  <div key={asset.path} className="crashlog-row">
                    <code>{asset.path}</code>
                    <span className={`crashlog-tag ${asset.status === 'missing' ? 'crashlog-tag-bad' : ''}`}>{asset.status}</span>
                    <Where objects={asset.objects} />
                  </div>
                ))}
              </div>

              {diff && (
                <div className="crashlog-section">
                  <div className="crashlog-head">Plugins: log vs current load order</div>
                  {diff.missingNow.length === 0 && diff.addedSince.length === 0 && diff.reordered.length === 0 && (
                    <div className="crashlog-hint">The load order matches the log.</div>
                  )}
                  {diff.missingNow.length > 0 && <div className="crashlog-row"><b>In the log, not loaded now ({diff.missingNow.length})</b> {diff.missingNow.join(', ')}</div>}
                  {diff.addedSince.length > 0 && <div className="crashlog-row"><b>Loaded now, not in the log ({diff.addedSince.length})</b> {diff.addedSince.join(', ')}</div>}
                  {diff.reordered.length > 0 && <div className="crashlog-row"><b>Moved ({diff.reordered.length})</b> {diff.reordered.join(', ')}</div>}
                </div>
              )}

              <details className="crashlog-section crashlog-details">
                <summary className="crashlog-head">Call stack ({result.callStack.length})</summary>
                {result.callStack.length === 0 && <div className="crashlog-hint">The log has no call stack.</div>}
                {result.callStack.map(frame => (
                  <div key={frame.index + frame.text} className="crashlog-row crashlog-mono">
                    <span className="crashlog-where">[{frame.index}]</span> {frame.module ? <b>{frame.module}</b> : null}
                    {frame.offset && <code>+{frame.offset}</code>} <span>{frame.text}</span>
                  </div>
                ))}
              </details>

              <details className="crashlog-section crashlog-details">
                <summary className="crashlog-head">F4SE plugins ({result.f4sePlugins.length})</summary>
                {result.f4sePlugins.length === 0 && <div className="crashlog-hint">The log lists no F4SE plugins.</div>}
                {result.f4sePlugins.map(dll => (
                  <div key={dll.name} className="crashlog-row"><b>{dll.name}</b> <span className="crashlog-where">{dll.version}</span></div>
                ))}
              </details>

              <details className="crashlog-section crashlog-details">
                <summary className="crashlog-head">Plugins in the log ({result.logPlugins.length})</summary>
                {result.logPlugins.length === 0 && <div className="crashlog-hint">The log has no plugin list.</div>}
                {result.logPlugins.map(plugin => (
                  <div key={plugin.slot + plugin.name} className="crashlog-row">
                    <code>[{plugin.slot}]</code> {plugin.name} {plugin.light && <span className="crashlog-tag">light</span>}
                  </div>
                ))}
              </details>

              <details className="crashlog-section crashlog-details">
                <summary className="crashlog-head">System and modules ({logModules.length} modules)</summary>
                {system && system.os && <div className="crashlog-row"><b>OS</b> {system.os}</div>}
                {system && system.cpu && <div className="crashlog-row"><b>CPU</b> {system.cpu}</div>}
                {system && system.gpus.map((gpu, index) => <div key={gpu + index} className="crashlog-row"><b>GPU</b> {gpu}</div>)}
                {system && system.memory && <div className="crashlog-row"><b>Memory</b> {system.memory}</div>}
                {(!system || system.entries.length === 0) && <div className="crashlog-hint">The log has no system specs.</div>}
                {logModules.map(module => (
                  <div key={module.name + module.base} className="crashlog-row crashlog-mono">
                    <b>{module.name}</b> {module.base && <code>{module.base}</code>} {module.path && <span className="crashlog-where">{module.path}</span>}
                  </div>
                ))}
              </details>
            </>
          )}
        </div>
      </div>
    </div>
  );
}
