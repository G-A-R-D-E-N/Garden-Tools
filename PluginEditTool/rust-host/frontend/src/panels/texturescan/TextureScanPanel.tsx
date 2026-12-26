import { useMemo, useState } from 'react';
import { ScanSearch, X, FolderOpen, Archive as ArchiveIcon } from 'lucide-react';
import { getArchive, type TextureFinding, type TextureScanResult, type TextureSeverity } from '../../core/backend';
import { onRustHost } from '../../core/unportedMethods';
import '../papyrus/PapyrusPanel.css';
import '../archive/ArchivePanel.css';
import './TextureScanPanel.css';

const LS = (k: string, d: string) => localStorage.getItem('texturescan.' + k) ?? d;
const setLS = (k: string, v: string) => localStorage.setItem('texturescan.' + k, v);

const SCAN_LIMIT = 5000;
const leaf = (path: string) => path.split(/[\\/]/).pop() ?? path;

interface Props {
  onClose: () => void;
  onOpenArchive?: (archivePath: string, filter: string) => void;
}

type Severity = 'all' | TextureSeverity;

function useTextureScan(host: ReturnType<typeof getArchive>, folder: string, plugin: string, threshold: string) {
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [result, setResult] = useState<TextureScanResult | null>(null);
  const [severity, setSeverity] = useState<Severity>('all');
  const [code, setCode] = useState('all');

  const canRun = !busy && !!host?.ScanTextures && (folder.trim() !== '' || plugin.trim() !== '');

  const run = async () => {
    if (!host?.ScanTextures || !canRun) return;
    setBusy(true);
    setError('');
    try {
      const parsedThreshold = Number.parseInt(threshold, 10);
      const large = Number.isFinite(parsedThreshold) && parsedThreshold >= 0 ? parsedThreshold : 4096;
      const raw = await host.ScanTextures(folder.trim(), '', plugin.trim(), SCAN_LIMIT, large);
      const parsed = JSON.parse(raw) as TextureScanResult;
      if (parsed.error) throw new Error(parsed.error);
      setResult(parsed);
      setSeverity('all');
      setCode('all');
    } catch (e) {
      setResult(null);
      setError(e instanceof Error ? e.message : String(e));
    } finally {
      setBusy(false);
    }
  };

  return { busy, error, result, severity, setSeverity, code, setCode, canRun, run };
}

function ScanResults({ result, scan, onOpenArchive }: {
  result: TextureScanResult;
  scan: ReturnType<typeof useTextureScan>;
  onOpenArchive: Props['onOpenArchive'];
}) {
  const { severity, setSeverity, code, setCode } = scan;
  const findings = useMemo(() => result.findings ?? [], [result]);
  const codes = useMemo(() => Array.from(new Set(findings.map(f => f.code))).sort(), [findings]);
  const shown = useMemo(
    () => findings.filter(f => (severity === 'all' || f.severity === severity) && (code === 'all' || f.code === code)),
    [findings, severity, code],
  );

  const openInArchive = (f: TextureFinding) => onOpenArchive?.(f.archive, leaf(f.path));

  return (
    <>
      <div className="archive-meta">
        {(result.texturesScanned ?? 0).toLocaleString()} textures in {(result.archivesScanned ?? 0).toLocaleString()} archives:{' '}
        {result.errors ?? 0} errors, {result.warnings ?? 0} warnings, {result.infos ?? 0} notes
        {result.truncated && <span className="archive-truncated"> -- list capped at {SCAN_LIMIT.toLocaleString()} findings</span>}
      </div>
      <div className="archive-toolbar">
        <select value={severity} onChange={e => setSeverity(e.target.value as 'all' | TextureSeverity)} aria-label="Severity filter">
          <option value="all">All severities</option>
          <option value="error">Errors</option>
          <option value="warning">Warnings</option>
          <option value="info">Notes</option>
        </select>
        <select value={code} onChange={e => setCode(e.target.value)} aria-label="Code filter">
          <option value="all">All codes</option>
          {codes.map(c => <option key={c} value={c}>{c}</option>)}
        </select>
        <span className="archive-meta">{shown.length.toLocaleString()} shown</span>
      </div>
      {findings.length === 0 ? (
        <div className="nif-view-empty">No problems found.</div>
      ) : (
        <table className="archive-table">
          <thead>
            <tr><th>Severity</th><th>Code</th><th>Texture</th><th>Details</th><th /></tr>
          </thead>
          <tbody>
            {shown.map((f, i) => (
              <tr key={`${f.archive}|${f.path}|${f.code}|${i}`} className={`texture-scan-${f.severity}`}>
                <td>{f.severity}</td>
                <td>{f.code}</td>
                <td className="archive-path" title={f.archive || f.path}>
                  {f.path}
                  {f.archive && <div className="texture-scan-archive">{leaf(f.archive)}</div>}
                </td>
                <td>{f.message}</td>
                <td>
                  {f.archive && onOpenArchive && (
                    <button className="sidebar-action-btn" onClick={() => openInArchive(f)} title="Open this archive in the Archive panel">
                      <ArchiveIcon size={12} /> Open in Archives
                    </button>
                  )}
                </td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
    </>
  );
}

export default function TextureScanPanel({ onClose, onOpenArchive }: Props) {
  const host = getArchive();
  const unavailable = !host?.ScanTextures;
  const [folder, setFolder] = useState(() => LS('folder', ''));
  const [plugin, setPlugin] = useState(() => LS('plugin', ''));
  const [threshold, setThreshold] = useState(() => LS('threshold', '4096'));
  const scan = useTextureScan(host, folder, plugin, threshold);
  const { busy, error, result, canRun, run } = scan;

  const editFolder = (v: string) => { setFolder(v); setLS('folder', v); };
  const editPlugin = (v: string) => { setPlugin(v); setLS('plugin', v); };
  const editThreshold = (v: string) => { setThreshold(v); setLS('threshold', v); };

  const browseFolder = async () => {
    const p = await host?.BrowseForFolder('Select a Data or mod folder to scan');
    if (p) editFolder(p);
  };
  const browsePlugin = async () => {
    const p = await host?.BrowseForFile('Select a plugin', 'Plugins (*.esp;*.esm;*.esl)|*.esp;*.esm;*.esl|All files|*.*');
    if (p) editPlugin(p);
  };

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel archive-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><ScanSearch size={16} /> Texture Scan</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {unavailable && <div className="papyrus-warn">{onRustHost()
          ? 'Texture scan is not available in this host yet.'
          : 'Texture scan bridge not available -- run the desktop app (not the browser dev server).'}</div>}

        <div className="archive-toolbar">
          <input className="archive-path-input" value={folder} onChange={e => editFolder(e.target.value)}
            placeholder="Data or mod folder (one per line)…" aria-label="Folder to scan" />
          <button className="sidebar-action-btn" onClick={browseFolder} disabled={unavailable || busy}><FolderOpen size={13} /> Folder…</button>
        </div>
        <div className="archive-toolbar">
          <input className="archive-path-input" value={plugin} onChange={e => editPlugin(e.target.value)}
            placeholder="Or a plugin: scan only its own archives…" aria-label="Plugin to scan" />
          <button className="sidebar-action-btn" onClick={browsePlugin} disabled={unavailable || busy}>Plugin…</button>
          <input className="texture-scan-threshold" value={threshold} onChange={e => editThreshold(e.target.value)}
            title="Warn above this width or height (0 disables)" aria-label="Large texture threshold" inputMode="numeric" />
          <button className="papyrus-run" onClick={run} disabled={!canRun}>{busy ? 'Scanning…' : 'Run scan'}</button>
        </div>

        <div className="archive-body">
          {error && <div className="papyrus-banner error"><span className="papyrus-banner-text">{error}</span></div>}
          {!result && !error && (
            <div className="nif-view-empty">{unavailable ? 'Texture scan unavailable.' : 'Pick a folder or plugin, then Run scan.'}</div>
          )}
          {result && <ScanResults result={result} scan={scan} onOpenArchive={onOpenArchive} />}
        </div>
      </div>
    </div>
  );
}
