import { useState } from 'react';
import { batchBuild, type BatchReport, type PresetSize } from './sliderStudioClient';
import { batchKey } from './sliderStudioModel';
import type { StudioNif, StudioPrefs, StudioStatus } from './useStudioBase';
import type { StudioLibrary } from './useStudioLibrary';

const OSP_OPEN = 'Outfit Studio project (*.osp)|*.osp|All files|*.*';

function pickedKeys(report: BatchReport | null, chosen: ReadonlySet<string>): string[] {
  return report === null ? [] : report.sets.map(s => batchKey(s.osp, s.set)).filter(key => chosen.has(key));
}

function nextChoice(which: 'all' | 'none' | 'invert', keys: string[], chosen: ReadonlySet<string>): ReadonlySet<string> {
  if (which === 'none') return new Set();
  return new Set(which === 'all' ? keys : keys.filter(k => !chosen.has(k)));
}

export function useStudioBatch(nif: StudioNif, status: StudioStatus, prefs: StudioPrefs, library: StudioLibrary) {
  const { guard, pick, setNotice } = status;
  const { settings, updateSettings, dual } = prefs;
  const { presetName, activePresetPath } = library;
  const [batchOsps, setBatchOsps] = useState<string[]>([]);
  const [batchOverwrite, setBatchOverwrite] = useState(false);
  const [batchSize, setBatchSize] = useState<PresetSize>('big');
  const [batchReport, setBatchReport] = useState<BatchReport | null>(null);
  const [batchChosen, setBatchChosen] = useState<ReadonlySet<string>>(new Set());

  const addBatchOsp = () => guard(async () => {
    const picked = await pick('Add an Outfit Studio .osp project to the batch', OSP_OPEN);
    if (picked && !batchOsps.includes(picked)) setBatchOsps([...batchOsps, picked]);
    setBatchReport(null);
    setBatchChosen(new Set());
  });

  const chooseFolder = (title: string, key: 'shapeData' | 'dataDir') => guard(async () => {
    const picked = nif ? await nif.BrowseForFolder(title) : '';
    if (!picked) return;
    updateSettings({ [key]: picked });
    if (key === 'shapeData') {
      setBatchReport(null);
      setBatchChosen(new Set());
    }
  });

  const runBatch = (dryRun: boolean) => guard(async () => {
    if (!nif) return;
    const chosenSets = pickedKeys(batchReport, batchChosen);
    if (!dryRun && batchReport !== null && chosenSets.length === 0) return;
    const report = await batchBuild(nif, {
      osps: batchOsps, sets: dryRun ? [] : [...new Set(chosenSets)], shapeData: settings.shapeData, dataDir: settings.dataDir,
      presetPath: presetName === '' ? '' : activePresetPath, preset: presetName, size: dual ? batchSize : 'big',
      overwrite: batchOverwrite,
    }, dryRun);
    setBatchReport(report);
    if (dryRun || batchReport === null) setBatchChosen(new Set(report.sets.filter(s => s.ok).map(s => batchKey(s.osp, s.set))));
    setNotice(`${dryRun ? 'Previewed' : 'Built'} ${report.built} sets${report.failed > 0 ? `, ${report.failed} failed` : ''}`);
  });

  const chooseBatch = (which: 'all' | 'none' | 'invert') => {
    if (!batchReport) return;
    const keys = batchReport.sets.filter(s => s.ok).map(s => batchKey(s.osp, s.set));
    setBatchChosen(nextChoice(which, keys, batchChosen));
  };

  const chosenCount = pickedKeys(batchReport, batchChosen).length;
  const batchReady = batchOsps.length > 0 && settings.shapeData !== '';

  return {
    batchOsps, setBatchOsps, batchOverwrite, setBatchOverwrite, batchSize, setBatchSize, batchReport, setBatchReport,
    batchChosen, setBatchChosen, chosenCount, batchReady, addBatchOsp, chooseFolder, runBatch, chooseBatch,
  };
}
