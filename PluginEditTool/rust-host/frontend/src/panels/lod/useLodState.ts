import { useEffect, useMemo, useRef, useState } from 'react';
import type { NifGeo } from '../nif/nifGeo';
import {
  levelOptions, type LodCandidates, type LodGenerateReport, type LodPlan, type LodVerifyReport, type LodWorld,
} from './lodClient';

const LS = (k: string, d: string) => localStorage.getItem('lod.' + k) ?? d;
const setLS = (k: string, v: string) => localStorage.setItem('lod.' + k, v);

export function useLodResults() {
  const [plan, setPlan] = useState<LodPlan | null>(null);
  const [report, setReport] = useState<LodGenerateReport | null>(null);
  const [verify, setVerify] = useState<LodVerifyReport | null>(null);
  const [candidates, setCandidates] = useState<LodCandidates | null>(null);
  const [selected, setSelected] = useState('');
  const [geo, setGeo] = useState<NifGeo | null>(null);
  const [previewPath, setPreviewPath] = useState('');
  const inputsVersion = useRef(0);

  const clear = () => {
    inputsVersion.current++;
    setPlan(null); setReport(null); setVerify(null); setCandidates(null);
    setSelected(''); setGeo(null); setPreviewPath('');
  };
  const version = () => inputsVersion.current;

  return {
    plan, setPlan, report, setReport, verify, setVerify, candidates, setCandidates,
    selected, setSelected, geo, setGeo, previewPath, setPreviewPath, clear, version,
  };
}

export function useLodInputs(clear: () => void) {
  const [pluginPaths, setPluginPathsState] = useState(() => LS('pluginPaths', ''));
  const [dataDir, setDataDir] = useState(() => LS('dataDir', ''));
  const dataDirRef = useRef(dataDir);
  const [archivePaths, setArchivePathsState] = useState(() => LS('archivePaths', ''));
  const [ledger, setLedger] = useState(() => LS('ledger', ''));

  useEffect(() => {
    if (localStorage.getItem('lod.dataDir')?.trim()) return;
    const settingsHost = window.chrome?.webview?.hostObjects?.settings;
    if (!settingsHost?.GetSettings) return;
    let cancelled = false;
    void settingsHost.GetSettings()
      .then(raw => {
        if (cancelled) return;
        const parsed = JSON.parse(raw) as { DataFolder?: unknown };
        const folder = typeof parsed.DataFolder === 'string' ? parsed.DataFolder.trim() : '';
        if (folder && !dataDirRef.current) {
          clear();
          dataDirRef.current = folder;
          setDataDir(current => current || folder);
        }
      })
      .catch(() => undefined);
    return () => { cancelled = true; };
  }, []);

  const store = (key: string, value: string, set: (v: string) => void) => {
    set(value);
    setLS(key, value);
  };
  const setPluginPaths = (value: string) => {
    if (value !== pluginPaths) clear();
    store('pluginPaths', value, setPluginPathsState);
  };
  const changeDataDir = (value: string) => {
    if (value !== dataDir) clear();
    dataDirRef.current = value;
    store('dataDir', value, setDataDir);
  };
  const setArchivePaths = (value: string) => {
    if (value !== archivePaths) clear();
    store('archivePaths', value, setArchivePathsState);
  };
  const saveLedger = (value: string) => store('ledger', value, setLedger);

  return { pluginPaths, setPluginPaths, dataDir, changeDataDir, archivePaths, setArchivePaths, ledger, saveLedger };
}

export function useLodWorlds() {
  const [worlds, setWorlds] = useState<LodWorld[]>([]);
  const [world, setWorld] = useState('');
  const [level, setLevel] = useState(4);
  const current = useMemo(() => worlds.find(w => w.name === world) ?? null, [worlds, world]);
  const levels = useMemo(() => levelOptions(current), [current]);
  return { worlds, setWorlds, world, setWorld, level, setLevel, levels };
}

export function useLodRunner() {
  const [busy, setBusy] = useState(false);
  const [banner, setBanner] = useState<{ kind: 'ok' | 'error'; text: string } | null>(null);
  const [log, setLog] = useState<string[]>([]);

  const appendLog = (line: string) =>
    setLog(prev => [`[${new Date().toLocaleTimeString()}] ${line}`, ...prev].slice(0, 200));

  const run = async (label: string, fn: () => Promise<void>, onFail?: () => void, clearBanner = true) => {
    setBusy(true);
    if (clearBanner) setBanner(null);
    try {
      await fn();
    } catch (e) {
      const message = e instanceof Error ? e.message : String(e);
      onFail?.();
      setBanner({ kind: 'error', text: message });
      appendLog(`✗ ${label} -- ${message}`);
    } finally {
      setBusy(false);
    }
  };

  return { busy, banner, setBanner, log, appendLog, run };
}
