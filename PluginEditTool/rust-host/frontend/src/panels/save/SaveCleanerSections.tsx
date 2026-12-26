import { CheckCircle2, Eye, FolderOpen, RefreshCw, ShieldCheck, Wrench } from 'lucide-react';
import type { SaveCleanResult } from '../../core/hosts/save';
import { formatBytes } from './saveClient';
import type { SaveCleaner } from './useSaveCleaner';

export function SaveToolbar({ cleaner }: { cleaner: SaveCleaner }) {
  const { filePath, busy, analysis } = cleaner;
  return (
    <header className="save-toolbar">
      <div className="save-toolbar-title">
        <Wrench size={16} />
        <h2>Save Cleaner &amp; Editor</h2>
      </div>

      <div className="save-picker-group">
        <input
          type="text"
          className="save-path-input"
          placeholder="Path to Fallout 4 save (.fos)..."
          aria-label="Save file path"
          value={filePath}
          onChange={(event) => cleaner.setFilePath(event.target.value)}
          onKeyDown={(event) => {
            if (event.key === 'Enter') {
              void cleaner.runAnalyze(filePath);
            }
          }}
        />
        <button
          type="button"
          className="button save-btn-icon"
          disabled={busy}
          onClick={() => void cleaner.handleBrowse()}
        >
          <FolderOpen size={14} />
          <span>Open .fos...</span>
        </button>
        <button
          type="button"
          className="button button-primary save-btn-icon"
          disabled={busy || filePath.trim().length === 0}
          onClick={() => {
            cleaner.setCleanReport(null);
            void cleaner.runAnalyze(filePath);
          }}
        >
          <RefreshCw size={14} className={busy ? 'save-spin' : ''} />
          <span>{analysis ? 'Re-Analyze' : 'Analyze'}</span>
        </button>
      </div>
    </header>
  );
}

export function CleanReportBanner({ cleanReport }: { cleanReport: SaveCleanResult }) {
  return (
    <div
      className={`save-banner ${cleanReport.dryRun ? 'save-banner-preview' : 'save-banner-success'}`}
      role="status"
    >
      <div className="save-banner-head">
        {cleanReport.dryRun ? <Eye size={15} /> : <CheckCircle2 size={15} />}
        <strong>{cleanReport.summary || (cleanReport.dryRun ? 'Preview only, no file was written' : 'Save cleaned')}</strong>
      </div>
      <div className="save-banner-stats">
        <span>Unattached: {cleanReport.removedUnattachedInstances}</span>
        <span>Undefined: {cleanReport.removedUndefinedElements}</span>
        <span>Threads: {cleanReport.terminatedThreads}</span>
        <span>Orphans: {cleanReport.removedOrphanChangeForms}</span>
        <span>Globals: {cleanReport.editedGlobals}</span>
        {!cleanReport.dryRun && (
          <span>
            Size: {formatBytes(cleanReport.originalSize)} -&gt; {formatBytes(cleanReport.cleanedSize)}
            {' '}({cleanReport.bytesSaved >= 0 ? `saved ${formatBytes(cleanReport.bytesSaved)}` : `+${formatBytes(-cleanReport.bytesSaved)}`})
          </span>
        )}
      </div>
    </div>
  );
}

export function CleanControls({ cleaner }: { cleaner: SaveCleaner }) {
  const { purgeUnattached, purgeUndefined, purgeOrphans, busy } = cleaner;
  const stagedThreadCount = cleaner.terminatedThreadIds.size;
  const stagedGlobalCount = Object.keys(cleaner.editedGlobals).length;
  return (
    <section className="save-controls-bar" aria-label="Safe cleaner controls">
      <div className="save-toggles">
        <label className="save-toggle">
          <input
            type="checkbox"
            checked={purgeUnattached}
            disabled={busy}
            onChange={(event) => cleaner.setPurgeUnattached(event.target.checked)}
          />
          <span>Clean Unattached Instances</span>
        </label>

        <label className="save-toggle">
          <input
            type="checkbox"
            checked={purgeUndefined}
            disabled={busy}
            onChange={(event) => cleaner.setPurgeUndefined(event.target.checked)}
          />
          <span>Clean Undefined Elements</span>
        </label>

        <label className="save-toggle">
          <input
            type="checkbox"
            checked={purgeOrphans}
            disabled={busy}
            onChange={(event) => cleaner.setPurgeOrphans(event.target.checked)}
          />
          <span>Purge Orphan ChangeForms</span>
        </label>
      </div>

      <div className="save-clean-actions">
        {(stagedThreadCount > 0 || stagedGlobalCount > 0) && (
          <span className="save-staged-chip">
            {stagedThreadCount > 0 ? `${stagedThreadCount} thread(s)` : ''}
            {stagedThreadCount > 0 && stagedGlobalCount > 0 ? ', ' : ''}
            {stagedGlobalCount > 0 ? `${stagedGlobalCount} global edit(s)` : ''}
            {' '}queued
          </span>
        )}
        <button
          type="button"
          className="button save-btn-icon"
          disabled={busy}
          onClick={() => void cleaner.handlePreviewClean()}
        >
          <Eye size={14} />
          <span>Preview Clean</span>
        </button>
        <button
          type="button"
          className="button button-primary save-btn-icon"
          disabled={busy}
          onClick={() => void cleaner.handleApplyClean()}
        >
          <ShieldCheck size={14} />
          <span>Clean &amp; Backup (.bak)</span>
        </button>
      </div>
    </section>
  );
}
