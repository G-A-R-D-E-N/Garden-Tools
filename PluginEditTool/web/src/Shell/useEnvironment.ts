import { useEffect, useState } from 'react';
import type { AppInterop, LoadOrderSummary, Mo2Status, RecordTypeEntry } from '../core/backend';
import { errorMessage } from '../core/errors';
import { useDialogs } from '../core/useDialogs';
import type { RecordNode } from './ExplorerTree';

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

export function useEnvironment({ setErrorStr, setProgress, setStatus }: {
  setErrorStr: (message: string) => void;
  setProgress: (value: number | null) => void;
  setStatus: (message: string) => void;
}) {
  const { confirm: askConfirm } = useDialogs();
  const [plugins, setPlugins] = useState<RecordNode[]>([]);
  const [backend, setBackend] = useState<AppInterop | null>(null);
  const [envLoading, setEnvLoading] = useState(false);
  const [envCancelling, setEnvCancelling] = useState(false);
  const [mo2Status, setMo2Status] = useState<Mo2Status | null>(null);
  const [recordTypes, setRecordTypes] = useState<RecordTypeEntry[]>([]);
  const [loadOrderSummary, setLoadOrderSummary] = useState<LoadOrderSummary | null>(null);
  const [envLoads, setEnvLoads] = useState(0);

  const refreshNavigator = async () => {
    const b = window.chrome?.webview?.hostObjects?.backend;
    if (!b) return;
    try {
      const [typesJson, summaryJson] = await Promise.all([
        b.GetRecordTypeIndex(), b.GetLoadOrderSummary(),
      ]);
      setRecordTypes(JSON.parse(typesJson));
      setLoadOrderSummary(JSON.parse(summaryJson));
    } catch (e) {
      setErrorStr(`Load-order summary failed: ${e}`);
    }
  };

  const refreshMo2Status = async () => {
    const b = window.chrome?.webview?.hostObjects?.appInterop as
      | { GetMo2Status?: () => Promise<unknown> }
      | undefined;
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
    const json = await b.GetPlugins();
    setPlugins(JSON.parse(json));
    setErrorStr("");

    await refreshNavigator();
    await refreshMo2Status();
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

  useEffect(() => {
    let cancelled = false;
    const tick = async () => {
      const b = window.chrome?.webview?.hostObjects?.appInterop as
        | { GetMo2Status?: () => Promise<unknown> }
        | undefined;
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
  }, [backend]);

  const isPendingReloadError = (err: unknown) =>
    String((err as { message?: string })?.message ?? err ?? '').includes('PluginHasPendingChanges');

  const confirmDiscardPendingReload = async () => askConfirm({
    title: 'Discard pending edits?',
    message: 'Loading the game replaces every loaded plugin from disk and will discard unsaved edits. Save those plugins first, or discard them to continue.',
    confirmLabel: 'Discard and reload',
    cancelLabel: 'Cancel',
    danger: true,
  });

  const reportLoadError = (err: unknown) => {
    if (isCancelledError(err)) setStatus('Environment load cancelled; the previous environment is unchanged.');
    else setErrorStr(errorMessage(err) ?? JSON.stringify(err));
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
      setErrorStr(errorMessage(err) ?? JSON.stringify(err));
    }
  };

  const handleLoadEnv = async (): Promise<boolean> => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b) return false;
    setEnvLoading(true);
    try {
      let loaded;
      try {
        loaded = await b.LoadDataFolder();
      } catch (err) {
        if (!isPendingReloadError(err)) throw err;
        if (!(await confirmDiscardPendingReload())) return false;
        loaded = await b.LoadDataFolder(true);
      }
      setEnvLoads(n => n + 1);
      await refreshPlugins();
      const failed = loaded?.errors ?? [];
      if (failed.length > 0) {
        const first = failed[0];
        setErrorStr(`${failed.length} plugin${failed.length === 1 ? '' : 's'} could not be read and ${failed.length === 1 ? 'was' : 'were'} skipped. First: ${first.plugin}: ${first.error}`);
      }
      return true;
    } catch (err) {
      reportLoadError(err);
      return false;
    } finally {
      endLoad();
    }
  };

  const openMo2Path = async (path: string): Promise<boolean> => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b || !path) return false;
    setEnvLoading(true);
    try {
      try {
        await b.OpenMo2Profile(path);
      } catch (err) {
        if (!isPendingReloadError(err)) throw err;
        if (!(await confirmDiscardPendingReload())) return false;
        await b.OpenMo2Profile(path, true);
      }
      setEnvLoads(n => n + 1);
      await refreshPlugins();
      return true;
    } catch (err) {
      reportLoadError(err);
      return false;
    } finally {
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
      setErrorStr(errorMessage(err) ?? JSON.stringify(err));
      return false;
    }
  };

  const handleLoadVanillaFolder = async (): Promise<boolean> => {
    const sHost = window.chrome?.webview?.hostObjects?.settings;
    if (!sHost?.BrowseFolder) {
      return await handleLoadEnv();
    }
    try {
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
      return await handleLoadEnv();
    } catch (err) {
      setErrorStr(errorMessage(err) ?? JSON.stringify(err));
      return false;
    }
  };

  return {
    plugins, setPlugins, backend, envLoading, envLoads, envCancelling, cancelEnvLoad, mo2Status, recordTypes, loadOrderSummary,
    refreshNavigator, refreshPlugins, handleLoadEnv, handleLoadMo2, handleOpenMo2Path: openMo2Path, handleLoadVanillaFolder,
  };
}
