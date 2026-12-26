import { useState } from 'react';
import type { SaveAnalysis, SaveCleanOptions, SaveCleanResult, SaveGlobalEdit } from '../../core/hosts/save';
import { analyzeSave, applyClean, browseForSave, previewClean } from './saveClient';

const messageOf = (err: unknown) => (err instanceof Error ? err.message : String(err));

function collectGlobalEdits(editedGlobals: Record<number, string>): { edits: SaveGlobalEdit[]; invalid: string | null } {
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

interface PurgeFlags {
  unattached: boolean;
  undefinedElements: boolean;
  orphans: boolean;
}

interface StagedEdits {
  terminatedThreadIds: Set<number>;
  editedGlobals: Record<number, string>;
}

function buildCleanOptions(purge: PurgeFlags, staged: StagedEdits, createBackup: boolean): { options: SaveCleanOptions | null; invalid: string | null } {
  const { edits, invalid } = collectGlobalEdits(staged.editedGlobals);
  if (invalid) {
    return { options: null, invalid };
  }
  return {
    options: {
      purgeUnattachedInstances: purge.unattached,
      purgeUndefinedElements: purge.undefinedElements,
      purgeOrphanChangeForms: purge.orphans,
      terminateThreadIds: Array.from(staged.terminatedThreadIds),
      globalEdits: edits,
      createBackup,
    },
    invalid: null,
  };
}

const terminateOnly = (threadId: number): SaveCleanOptions => ({
  purgeUnattachedInstances: false,
  purgeUndefinedElements: false,
  purgeOrphanChangeForms: false,
  terminateThreadIds: [threadId],
  globalEdits: [],
  createBackup: true,
});

/** Ties a clean to the save the report was made from, so the host refuses one that has since changed. */
const boundTo = (analysis: SaveAnalysis, options: SaveCleanOptions): SaveCleanOptions => ({
  ...options,
  expectedFingerprint: analysis.fingerprint,
  loadOrderIsInstalled: true,
});

/** Asks before cleaning removes data on account of plugins the load order lacks. */
function confirmRemoval(analysis: SaveAnalysis, options: SaveCleanOptions): boolean {
  const count = analysis.health.missingPlugins.length + analysis.health.missingLightPlugins.length;
  if (count === 0 || !(options.purgeUnattachedInstances || options.purgeOrphanChangeForms)) return true;
  const plugins = `${count.toLocaleString()} plugin${count === 1 ? '' : 's'}`;
  return window.confirm(
    `Not active in ${analysis.pluginCheck.source}: ${plugins} used by this save.\n\n`
      + 'Cleaning removes data belonging to them from the save. Continue?',
  );
}

function useStagedEdits() {
  const [terminatedThreadIds, setTerminatedThreadIds] = useState<Set<number>>(() => new Set());
  const [editedGlobals, setEditedGlobals] = useState<Record<number, string>>({});

  function clearStaged() {
    setTerminatedThreadIds(new Set());
    setEditedGlobals({});
  }

  function dropTerminatedThread(threadId: number) {
    setTerminatedThreadIds((prev) => {
      const next = new Set(prev);
      next.delete(threadId);
      return next;
    });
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

  return {
    terminatedThreadIds, editedGlobals, clearStaged, dropTerminatedThread,
    handleToggleTerminateThread, handleEditGlobal, handleResetGlobal,
  };
}

export function useSaveCleaner(initialPath: string) {
  const [filePath, setFilePath] = useState(initialPath);
  const [analysis, setAnalysis] = useState<SaveAnalysis | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [cleanReport, setCleanReport] = useState<SaveCleanResult | null>(null);

  const [purgeUnattached, setPurgeUnattached] = useState(true);
  const [purgeUndefined, setPurgeUndefined] = useState(true);
  const [purgeOrphans, setPurgeOrphans] = useState(false);
  const staged = useStagedEdits();
  const purge = { unattached: purgeUnattached, undefinedElements: purgeUndefined, orphans: purgeOrphans };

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
      staged.clearStaged();
    } catch (err) {
      setError(messageOf(err));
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
      setError(messageOf(err));
    }
  }

  async function handlePreviewClean() {
    if (!analysis) return;
    const { options, invalid } = buildCleanOptions(purge, staged, false);
    if (!options) {
      setError(invalid);
      return;
    }
    setBusy(true);
    setError(null);
    try {
      const result = await previewClean(analysis.path, boundTo(analysis, options), analysis.pluginCheck.loadOrder);
      setCleanReport(result);
    } catch (err) {
      setError(messageOf(err));
    } finally {
      setBusy(false);
    }
  }

  async function handleApplyClean() {
    if (!analysis) return;
    const { options, invalid } = buildCleanOptions(purge, staged, true);
    if (!options) {
      setError(invalid);
      return;
    }
    if (!confirmRemoval(analysis, options)) return;
    setBusy(true);
    setError(null);
    try {
      const result = await applyClean(analysis.path, boundTo(analysis, options), analysis.pluginCheck.loadOrder);
      setCleanReport(result);
      const refreshed = await analyzeSave(analysis.path);
      setAnalysis(refreshed);
      staged.clearStaged();
    } catch (err) {
      setError(messageOf(err));
    } finally {
      setBusy(false);
    }
  }

  async function handleTerminateThreadNow(threadId: number) {
    if (!analysis) return;
    setBusy(true);
    setError(null);
    try {
      const result = await applyClean(analysis.path, boundTo(analysis, terminateOnly(threadId)), analysis.pluginCheck.loadOrder);
      setCleanReport(result);
      const refreshed = await analyzeSave(analysis.path);
      setAnalysis(refreshed);
      staged.dropTerminatedThread(threadId);
    } catch (err) {
      setError(messageOf(err));
    } finally {
      setBusy(false);
    }
  }

  return {
    filePath, setFilePath, analysis, busy, error, cleanReport, setCleanReport,
    purgeUnattached, setPurgeUnattached, purgeUndefined, setPurgeUndefined, purgeOrphans, setPurgeOrphans,
    terminatedThreadIds: staged.terminatedThreadIds, editedGlobals: staged.editedGlobals,
    handleToggleTerminateThread: staged.handleToggleTerminateThread,
    handleEditGlobal: staged.handleEditGlobal, handleResetGlobal: staged.handleResetGlobal,
    runAnalyze, handleBrowse, handlePreviewClean, handleApplyClean, handleTerminateThreadNow,
  };
}

export type SaveCleaner = ReturnType<typeof useSaveCleaner>;
