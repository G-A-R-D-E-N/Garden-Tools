import { Archive, CheckCircle2, FolderOpen } from 'lucide-react';
import { type ModExportResult } from '../../core/backend';
import { PackOptionsFields } from '../archive/packOptions';
import { formatBytes } from './exportModel';
import { type ExportSettings } from './useExportSettings';

export function FormatPicker({ format, onChange }: {
  format: ExportSettings['format'];
  onChange: (format: ExportSettings['format']) => void;
}) {
  return (
    <div className="mod-export-field">
      <span>Package format</span>
      <div className="mod-export-format-grid" role="radiogroup" aria-label="Export format">
        <button
          type="button"
          role="radio"
          aria-checked={format === 'ba2'}
          className={`mod-export-format-card${format === 'ba2' ? ' active' : ''}`}
          onClick={() => onChange('ba2')}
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
          onClick={() => onChange('loose')}
        >
          <FolderOpen size={16} />
          <strong>Loose Files</strong>
          <span>Standard Fallout 4 Data/ folder layout for MO2 / Vortex</span>
        </button>
      </div>
    </div>
  );
}

export function ExportOptions({ settings, busy }: { settings: ExportSettings; busy: boolean }) {
  return (
    <div className="mod-export-options">
      {settings.format === 'ba2' && (
        <PackOptionsFields value={settings.packOptions} onChange={settings.setPackOptions} disabled={busy} />
      )}
      <label className="mod-export-check">
        <input type="checkbox" checked={settings.autoSavePlugins} onChange={e => settings.setAutoSavePlugins(e.target.checked)} />
        <span>Save unsaved plugins before export</span>
      </label>
      <label className="mod-export-check">
        <input type="checkbox" checked={settings.autoCompileScripts} onChange={e => settings.setAutoCompileScripts(e.target.checked)} />
        <span>Compile modified .psc Papyrus scripts before export</span>
      </label>
      <label className="mod-export-check">
        <input type="checkbox" checked={settings.includeSources} onChange={e => settings.setIncludeSources(e.target.checked)} />
        <span>Include .psc sources in the export</span>
      </label>
      <label className="mod-export-check">
        <input type="checkbox" checked={settings.overwrite} onChange={e => settings.setOverwrite(e.target.checked)} />
        <span>Overwrite existing files in output folder</span>
      </label>
    </div>
  );
}

export function ExportReport({ report, onOpen }: { report: ModExportResult; onOpen: () => void }) {
  return (
    <div className="mod-export-status ok">
      <div className="mod-export-status-head">
        <CheckCircle2 size={15} />
        <strong>Exported {report.modName} ({report.format === 'ba2' ? 'BA2 Archives' : 'Loose Files'})</strong>
        <button type="button" className="papyrus-copy" onClick={onOpen}>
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
  );
}
