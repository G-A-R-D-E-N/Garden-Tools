import { useEffect, useRef, useState, type Dispatch, type SetStateAction } from 'react';
import { getCell, type AppInterop, type LoadOrderSummary, type Mo2Status, type RecordTypeEntry } from '../core/backend';
import { errorMessage } from '../core/errors';
import type { SettingsHost } from '../core/hosts/settings';
import { useDialogs } from '../core/useDialogs';
import type { RecordNode } from './ExplorerTree';
import { preloadDataFiles } from '../dataFiles/dataFilesClient';
import { resetPreviews } from '../assetBrowser/preview/usePreviewQueue';

const parseMo2Status = (raw: unknown): Mo2Status | null => {
  try {
    const value = typeof raw === 'string' ? JSON.parse(raw) : raw;
    if (!value || typeof value !== 'object') return null;
    return value as Mo2Status;
  } catch {
    return null;
  }
};

const isCancelledError = (err: unknown) =>
  /(^|: )Cancelled: /.test(String((err as { message?: string })?.message ?? err ?? ''));

interface EnvironmentUi {
  setErrorStr: Dispatch<SetStateAction<string>>;
  setProgress: (value: number | null) => void;
  setStatus: (message: string) => void;
}

const describeError = (err: unknown) => errorMessage(err) ?? JSON.stringify(err);

const isPendingReloadError = (err: unknown) =>
  String((err as { message?: string })?.message ?? err ?? '').includes('PluginHasPendingChanges');

const mo2Host = () => window.chrome?.webview?.hostObjects?.appInterop as
  | { GetMo2Status?: () => Promise<unknown> }
  | undefined;

function loadFailureMessage(failed: { plugin: string; error: string }[]) {
  const [first] = failed;
  const many = failed.length !== 1;
  return `${failed.length} plugin${many ? 's' : ''} could not be read and ${many ? 'were' : 'was'} skipped. First: ${first.plugin}: ${first.error}`;
}

async function pickGameFolder(
  sHost: SettingsHost,
  setErrorStr: (message: string) => void,
): Promise<boolean> {
  let parsed: Record<string, unknown> = {};
  if (sHost.GetSettings) {
    try { parsed = JSON.parse(await sHost.GetSettings()) as Record<string, unknown>; } catch { parsed = {}; }
  }
  const current = String(parsed.DataFolder || parsed.Fallout4Path || '');
  const picked = await sHost.BrowseFolder('Choose Fallout 4 game folder or Data folder', current);
  if (!picked) return false;
  const trimmed = picked.replace(/[\\/]+$/, '');
  const sep = trimmed.includes('\\') ? '\\' : '/';
  if (/[\\/]data$/i.test(trimmed)) {
    parsed.DataFolder = trimmed;
  } else {
    parsed.Fallout4Path = trimmed;
    parsed.DataFolder = `${trimmed}${sep}Data`;
  }
  if (sHost.SaveSettings) {
    const saveResult = await sHost.SaveSettings(JSON.stringify(parsed));
    if (typeof saveResult === 'string' && !saveResult.startsWith('Settings saved')) {
      setErrorStr(saveResult || 'Failed to save selected game folder.');
      return false;
    }
  }
  return true;
}

function useLoadTracking({ setErrorStr, setProgress, setStatus }: EnvironmentUi) {
  const [envLoading, setEnvLoading] = useState(false);
  const [envCancelling, setEnvCancelling] = useState(false);
  const [envLoads, setEnvLoads] = useState(0);

  const reportLoadError = (err: unknown) => {
    if (isCancelledError(err)) setStatus('Environment load cancelled; the previous environment is unchanged.');
    else setErrorStr(describeError(err));
  };

  const endLoad = () => {
    setProgress(null);
    setEnvLoading(false);
    setEnvCancelling(false);
  };

  const cancelEnvLoad = async () => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b?.CancelLoad || envCancelling) return;
    setEnvCancelling(true);
    try {
      const result = await b.CancelLoad();
      if (!result?.cancelled) setEnvCancelling(false);
    } catch (err) {
      setEnvCancelling(false);
      setErrorStr(describeError(err));
    }
  };

  return {
    envLoading, envCancelling, envLoads, cancelEnvLoad, reportLoadError, endLoad,
    startLoad: () => setEnvLoading(true),
    countLoad: () => {
      resetPreviews();
      setEnvLoads(n => n + 1);
    },
  };
}

function useGameLoaders(
  { startLoad, countLoad, endLoad, reportLoadError }: ReturnType<typeof useLoadTracking>,
  refreshPlugins: () => Promise<void>,
  setErrorStr: EnvironmentUi['setErrorStr'],
) {
  const { confirm: askConfirm } = useDialogs();
  // Constraint: one environment load at a time; a second one would race the first.
  const loading = useRef(false);

  const confirmDiscardPendingReload = async () => askConfirm({
    title: 'Discard pending edits?',
    message: 'Loading the game replaces every loaded plugin from disk and will discard unsaved edits. Save those plugins first, or discard them to continue.',
    confirmLabel: 'Discard and reload',
    cancelLabel: 'Cancel',
    danger: true,
  });

  const handleLoadEnv = async (): Promise<boolean> => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b || loading.current) return false;
    loading.current = true;
    startLoad();
    try {
      let loaded;
      try {
        loaded = await b.LoadDataFolder();
      } catch (err) {
        if (!isPendingReloadError(err)) throw err;
        if (!(await confirmDiscardPendingReload())) return false;
        loaded = await b.LoadDataFolder(true);
      }
      countLoad();
      await refreshPlugins();
      const failed = loaded?.errors ?? [];
      if (failed.length > 0) {
        const message = loadFailureMessage(failed);
        setErrorStr(prev => (prev ? `${message} ${prev}` : message));
      }
      return true;
    } catch (err) {
      reportLoadError(err);
      return false;
    } finally {
      loading.current = false;
      endLoad();
    }
  };

  const openMo2Path = async (path: string): Promise<boolean> => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b || !path || loading.current) return false;
    loading.current = true;
    startLoad();
    try {
      try {
        await b.OpenMo2Profile(path);
      } catch (err) {
        if (!isPendingReloadError(err)) throw err;
        if (!(await confirmDiscardPendingReload())) return false;
        await b.OpenMo2Profile(path, true);
      }
      countLoad();
      await refreshPlugins();
      return true;
    } catch (err) {
      reportLoadError(err);
      return false;
    } finally {
      loading.current = false;
      endLoad();
    }
  };

  const handleLoadMo2 = async (): Promise<boolean> => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b) return false;
    try {
      const path = await b.BrowseForMo2Folder();
      if (!path) return false;
      return await openMo2Path(path);
    } catch (err) {
      setErrorStr(describeError(err));
      return false;
    }
  };

  const handleLoadVanillaFolder = async (): Promise<boolean> => {
    const sHost = window.chrome?.webview?.hostObjects?.settings;
    if (!sHost?.BrowseFolder) {
      return await handleLoadEnv();
    }
    try {
      if (!(await pickGameFolder(sHost, setErrorStr))) return false;
      return await handleLoadEnv();
    } catch (err) {
      setErrorStr(describeError(err));
      return false;
    }
  };

  return { handleLoadEnv, handleLoadMo2, handleOpenMo2Path: openMo2Path, handleLoadVanillaFolder };
}

function useMo2Polling(backend: AppInterop | null, setMo2Status: (status: Mo2Status | null) => void) {
  useEffect(() => {
    let cancelled = false;
    const tick = async () => {
      const b = mo2Host();
      if (!b?.GetMo2Status) return;
      try {
        const next = parseMo2Status(await b.GetMo2Status());
        if (!cancelled) setMo2Status(next);
      } catch {
        if (!cancelled) setMo2Status(null);
      }
    };
    void tick();
    const id = window.setInterval(tick, 2500);
    return () => {
      cancelled = true;
      window.clearInterval(id);
    };
  }, [backend, setMo2Status]);
}

export function useEnvironment(ui: EnvironmentUi) {
  const { setErrorStr } = ui;
  const [plugins, setPlugins] = useState<RecordNode[]>([]);
  const [backend, setBackend] = useState<AppInterop | null>(null);
  const [mo2Status, setMo2Status] = useState<Mo2Status | null>(null);
  const [recordTypes, setRecordTypes] = useState<RecordTypeEntry[]>([]);
  const [loadOrderSummary, setLoadOrderSummary] = useState<LoadOrderSummary | null>(null);
  const tracking = useLoadTracking(ui);
  const { envLoading, envLoads, envCancelling, cancelEnvLoad } = tracking;
  const pluginRead = useRef(0);

  const refreshNavigator = async () => {
    const b = window.chrome?.webview?.hostObjects?.backend;
    if (!b) return;
    const read = pluginRead.current;
    try {
      const [typesJson, summaryJson] = await Promise.all([
        b.GetRecordTypeIndex(), b.GetLoadOrderSummary(),
      ]);
      if (read !== pluginRead.current) return;
      setRecordTypes(JSON.parse(typesJson));
      setLoadOrderSummary(JSON.parse(summaryJson));
    } catch (e) {
      if (read !== pluginRead.current) return;
      setErrorStr(`Load-order summary failed: ${e}`);
    }
  };

  const refreshMo2Status = async () => {
    const b = mo2Host();
    if (!b?.GetMo2Status) return;
    try {
      setMo2Status(parseMo2Status(await b.GetMo2Status()));
    } catch {
      setMo2Status(null);
    }
  };

  const refreshPlugins = async () => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b) return;
    // Clear before the first await: a load's tab re-read reports while this is still running.
    setErrorStr("");
    const read = ++pluginRead.current;
    let json: string;
    try {
      json = await b.GetPlugins();
    } catch (err) {
      if (read !== pluginRead.current) return;
      throw err;
    }
    // Ordering: only the newest plugin read may publish; an older one can reply after it.
    if (read !== pluginRead.current) return;
    setPlugins(JSON.parse(json));

    await refreshNavigator();
    await refreshMo2Status();
    preloadDataFiles();
    const cellHost = getCell();
    if (cellHost?.ListCells) {
      void Promise.resolve(cellHost.ListCells({ query: '', kind: 'all', offset: 0, limit: 1 })).catch(() => {});
    }
  };

  useEffect(() => {
    const init = async () => {
      try {
        if (window.chrome?.webview?.hostObjects?.appInterop) {
          const b = window.chrome.webview.hostObjects.appInterop;
          setBackend(() => b);
          await refreshPlugins();
        }
      } catch (err) {
        console.error("Init Error:", err);
        setErrorStr(errorMessage(err) ?? (JSON.stringify(err) || String(err)));
      }
    };
    init();
  }, []);

  useMo2Polling(backend, setMo2Status);
  const loaders = useGameLoaders(tracking, refreshPlugins, setErrorStr);

  return {
    plugins, setPlugins, backend, envLoading, envLoads, envCancelling, cancelEnvLoad, mo2Status, recordTypes, loadOrderSummary,
    refreshNavigator, refreshPlugins, ...loaders,
  };
}
