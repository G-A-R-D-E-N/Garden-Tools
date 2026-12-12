import { useState } from 'react';
import {
  CheckCircle2,
  Eye,
  FolderOpen,
  RefreshCw,
  ShieldCheck,
  Sparkles,
  Wrench,
} from 'lucide-react';
import type {
  SaveAnalysis,
  SaveCleanOptions,
  SaveCleanResult,
  SaveGlobalEdit,
} from '../../core/hosts/save';
import {
  analyzeSave,
  applyClean,
  browseForSave,
  formatBytes,
  previewClean,
} from './saveClient';
import type { InspectorTab } from './saveClient';
import SaveHealthDashboard from './SaveHealthDashboard';
import SaveInspectorTabs from './SaveInspectorTabs';
import './SaveCleanerPanel.css';

interface SaveCleanerPanelProps {
  initialPath?: string;
}

export default function SaveCleanerPanel({ initialPath = '' }: SaveCleanerPanelProps) {
  const [filePath, setFilePath] = useState(initialPath);
  const [analysis, setAnalysis] = useState<SaveAnalysis | null>(null);
  const [activeTab, setActiveTab] = useState<InspectorTab>('scripts');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [cleanReport, setCleanReport] = useState<SaveCleanResult | null>(null);

  const [purgeUnattached, setPurgeUnattached] = useState(true);
  const [purgeUndefined, setPurgeUndefined] = useState(true);
  const [purgeOrphans, setPurgeOrphans] = useState(false);
  const [terminatedThreadIds, setTerminatedThreadIds] = useState<Set<number>>(() => new Set());
  const [editedGlobals, setEditedGlobals] = useState<Record<number, string>>({});

  async function runAnalyze(targetPath: string) {
    const trimmed = targetPath.trim();
    if (!trimmed) {
      setError('Enter or browse for a Fallout 4 .fos save file.');
      return;
    }
    setBusy(true);
    setError(null);
    try {
      const report = await analyzeSave(trimmed);
      setAnalysis(report);
      setFilePath(report.path);
      setTerminatedThreadIds(new Set());
      setEditedGlobals({});
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err));
    } finally {
      setBusy(false);
    }
  }

  async function handleBrowse() {
    setError(null);
    try {
      const chosen = await browseForSave(filePath || undefined);
      if (chosen) {
        setFilePath(chosen);
        setCleanReport(null);
        await runAnalyze(chosen);
      }
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err));
    }
  }

  function collectGlobalEdits(): { edits: SaveGlobalEdit[]; invalid: string | null } {
    const edits: SaveGlobalEdit[] = [];
    for (const [rawId, rawValue] of Object.entries(editedGlobals)) {
      const parsed = Number(rawValue);
      if (rawValue.trim() === '' || !Number.isFinite(parsed)) {
        return { edits: [], invalid: `Global 0x${Number(rawId).toString(16).toUpperCase()} has a non-numeric value.` };
      }
      edits.push({ formId: Number(rawId), value: parsed });
    }
    return { edits, invalid: null };
  }

  function buildCleanOptions(createBackup: boolean): { options: SaveCleanOptions | null; invalid: string | null } {
    const { edits, invalid } = collectGlobalEdits();
    if (invalid) {
      return { options: null, invalid };
    }
    return {
      options: {
        purgeUnattachedInstances: purgeUnattached,
        purgeUndefinedElements: purgeUndefined,
        purgeOrphanChangeForms: purgeOrphans,
        terminateThreadIds: Array.from(terminatedThreadIds),
        globalEdits: edits,
        createBackup,
      },
      invalid: null,
    };
  }

  async function handlePreviewClean() {
    if (!analysis) return;
    const { options, invalid } = buildCleanOptions(false);
    if (!options) {
      setError(invalid);
      return;
    }
    setBusy(true);
    setError(null);
    try {
      const result = await previewClean(analysis.path, options);
      setCleanReport(result);
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err));
    } finally {
      setBusy(false);
    }
  }

  async function handleApplyClean() {
    if (!analysis) return;
    const { options, invalid } = buildCleanOptions(true);
    if (!options) {
      setError(invalid);
      return;
    }
    setBusy(true);
    setError(null);
    try {
      const result = await applyClean(analysis.path, options);
      setCleanReport(result);
      const refreshed = await analyzeSave(analysis.path);
      setAnalysis(refreshed);
      setTerminatedThreadIds(new Set());
      setEditedGlobals({});
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err));
    } finally {
      setBusy(false);
    }
  }

  async function handleTerminateThreadNow(threadId: number) {
    if (!analysis) return;
    setBusy(true);
    setError(null);
    try {
      const result = await applyClean(analysis.path, {
        purgeUnattachedInstances: false,
        purgeUndefinedElements: false,
        purgeOrphanChangeForms: false,
        terminateThreadIds: [threadId],
        globalEdits: [],
        createBackup: true,
      });
      setCleanReport(result);
      const refreshed = await analyzeSave(analysis.path);
      setAnalysis(refreshed);
      setTerminatedThreadIds((prev) => {
        const next = new Set(prev);
        next.delete(threadId);
        return next;
      });
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err));
    } finally {
      setBusy(false);
    }
  }

  function handleToggleTerminateThread(threadId: number) {
    setTerminatedThreadIds((prev) => {
      const next = new Set(prev);
      if (next.has(threadId)) {
        next.delete(threadId);
      } else {
        next.add(threadId);
      }
      return next;
    });
  }

  function handleEditGlobal(formId: number, rawValue: string) {
    setEditedGlobals((prev) => ({ ...prev, [formId]: rawValue }));
  }

  function handleResetGlobal(formId: number) {
    setEditedGlobals((prev) => {
      const next = { ...prev };
      delete next[formId];
      return next;
    });
  }

  const stagedThreadCount = terminatedThreadIds.size;
  const stagedGlobalCount = Object.keys(editedGlobals).length;

  return (
    <div className="save-cleaner-panel">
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
            onChange={(event) => setFilePath(event.target.value)}
            onKeyDown={(event) => {
              if (event.key === 'Enter') {
                void runAnalyze(filePath);
              }
            }}
          />
          <button
            type="button"
            className="button save-btn-icon"
            disabled={busy}
            onClick={() => void handleBrowse()}
          >
            <FolderOpen size={14} />
            <span>Open .fos...</span>
          </button>
          <button
            type="button"
            className="button button-primary save-btn-icon"
            disabled={busy || filePath.trim().length === 0}
            onClick={() => {
              setCleanReport(null);
              void runAnalyze(filePath);
            }}
          >
            <RefreshCw size={14} className={busy ? 'save-spin' : ''} />
            <span>{analysis ? 'Re-Analyze' : 'Analyze'}</span>
          </button>
        </div>
      </header>

      {error && (
        <div className="save-banner save-banner-error" role="alert">
          <span>{error}</span>
        </div>
      )}

      {cleanReport && (
        <div
          className={`save-banner ${cleanReport.dryRun ? 'save-banner-preview' : 'save-banner-success'}`}
          role="status"
        >
          <div className="save-banner-head">
            {cleanReport.dryRun ? <Eye size={15} /> : <CheckCircle2 size={15} />}
            <strong>{cleanReport.summary}</strong>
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
      )}

      {!analysis ? (
        <div className="save-empty-state">
          <Sparkles size={36} className="save-empty-icon" />
          <h3>Inspect &amp; Clean Fallout 4 Saves Natively</h3>
          <p>
            Open any <code>.fos</code> save file to audit Papyrus string table usage,
            spot missing MO2 plugins, inspect active VM threads and globals, and safely clean
            unattached instances with automatic <code>.bak</code> backups.
          </p>
          <button
            type="button"
            className="button button-primary save-btn-icon"
            disabled={busy}
            onClick={() => void handleBrowse()}
          >
            <FolderOpen size={15} />
            <span>Choose Save File (.fos)</span>
          </button>
        </div>
      ) : (
        <div className="save-content">
          <SaveHealthDashboard analysis={analysis} onSelectTab={setActiveTab} />

          <section className="save-controls-bar" aria-label="Safe cleaner controls">
            <div className="save-toggles">
              <label className="save-toggle">
                <input
                  type="checkbox"
                  checked={purgeUnattached}
                  disabled={busy}
                  onChange={(event) => setPurgeUnattached(event.target.checked)}
                />
                <span>Clean Unattached Instances</span>
              </label>

              <label className="save-toggle">
                <input
                  type="checkbox"
                  checked={purgeUndefined}
                  disabled={busy}
                  onChange={(event) => setPurgeUndefined(event.target.checked)}
                />
                <span>Clean Undefined Elements</span>
              </label>

              <label className="save-toggle">
                <input
                  type="checkbox"
                  checked={purgeOrphans}
                  disabled={busy}
                  onChange={(event) => setPurgeOrphans(event.target.checked)}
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
                onClick={() => void handlePreviewClean()}
              >
                <Eye size={14} />
                <span>Preview Clean</span>
              </button>
              <button
                type="button"
                className="button button-primary save-btn-icon"
                disabled={busy}
                onClick={() => void handleApplyClean()}
              >
                <ShieldCheck size={14} />
                <span>Clean &amp; Backup (.bak)</span>
              </button>
            </div>
          </section>

          <SaveInspectorTabs
            analysis={analysis}
            activeTab={activeTab}
            onTabChange={setActiveTab}
            terminatedThreadIds={terminatedThreadIds}
            onToggleTerminateThread={handleToggleTerminateThread}
            onTerminateThreadNow={(threadId) => void handleTerminateThreadNow(threadId)}
            editedGlobals={editedGlobals}
            onEditGlobal={handleEditGlobal}
            onResetGlobal={handleResetGlobal}
            busy={busy}
          />
        </div>
      )}
    </div>
  );
}
