import { useState } from 'react';
import {
  getArchive, getBackend, getPapyrus, type ModExportRequest, type ModExportResult,
} from '../../core/backend';
import { errorText } from '../../core/errors';
import { type ModChangeEntry } from '../../core/modChangeLedger';
import { collectExportInputs, exportProblem, saveDirtyPlugins } from './exportModel';
import { type ExportSettings } from './useExportSettings';

export function useModExport(
  changes: readonly ModChangeEntry[],
  settings: ExportSettings,
  pluginPathMap: Record<string, string>,
  setError: (error: string) => void,
) {
  const [busy, setBusy] = useState(false);
  const [stepText, setStepText] = useState('');
  const [report, setReport] = useState<ModExportResult | null>(null);

  const run = async () => {
    const archive = getArchive();
    const backend = getBackend();
    const papyrus = getPapyrus();
    if (!archive || typeof archive.ExportMod !== 'function') return;
    const { modName, outputDir, format, packOptions, overwrite, autoSavePlugins } = settings;
    const trimmedName = modName.trim();
    const trimmedOut = outputDir.trim();
    const chosen = changes.filter(c => c.included);
    const problem = exportProblem(trimmedName, trimmedOut, chosen.length);
    if (problem) {
      setError(problem);
      return;
    }

    setBusy(true);
    setError('');
    setReport(null);

    try {
      if (autoSavePlugins && backend) await saveDirtyPlugins(backend, chosen, setStepText);

      const { autoCompileScripts, includeSources } = settings;
      const { plugins, assets } = await collectExportInputs(
        chosen,
        { pluginPathMap, autoCompileScripts, includeSources, papyrus },
        setStepText,
      );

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
    const archive = getArchive();
    if (!archive || !report?.outputDir) return;
    const err = await archive.OpenFolder(report.outputDir);
    if (err) setError('Could not open output folder: ' + err);
  };

  return { busy, stepText, report, run, openOutput };
}
