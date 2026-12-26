import { useCallback, useEffect, useRef, useState } from 'react';
import { LogIn, RefreshCw, Wrench } from 'lucide-react';
import { errorText } from '../core/errors';

const settingsHost = () => window.chrome?.webview?.hostObjects?.settings;

async function readOpenCodeSettings() {
  const h = settingsHost();
  if (!h?.GetSettings) return null;
  const raw = JSON.parse(await h.GetSettings()) as { OpenCodePath?: string; OpenCodeModel?: string };
  return { path: raw.OpenCodePath ?? '', model: raw.OpenCodeModel ?? '' };
}

interface OpenCodeCardProps {
  openCodeModel: string;
  onModelChange: (model: string) => void;
  onSettingsErrorChange?: (hasError: boolean) => void;
}

type SetStatus = (status: string) => void;

function useOpenCodeInfo(setStatus: SetStatus) {
  const [openCodeModels, setOpenCodeModels] = useState<string[]>([]);
  const [authSummary, setAuthSummary] = useState('');
  const [loggedIn, setLoggedIn] = useState(false);
  const [loadingModels, setLoadingModels] = useState(false);

  const loadOpenCodeInfo = useCallback(async (cliPath: string) => {
    const h = settingsHost();
    if (!h) return;
    setLoadingModels(true);
    try {
      if (h.OpenCodeAuthStatus) {
        const auth = JSON.parse(await h.OpenCodeAuthStatus(cliPath)) as { loggedIn?: boolean; summary?: string };
        setLoggedIn(!!auth.loggedIn);
        setAuthSummary(auth.summary || '');
      }
      if (h.ListOpenCodeModels) {
        const res = JSON.parse(await h.ListOpenCodeModels(cliPath)) as { ok?: boolean; models?: string[]; error?: string };
        if (res.ok && Array.isArray(res.models)) {
          setOpenCodeModels(res.models);
          setStatus('');
        } else if (res.error) {
          setStatus(res.error);
        }
      }
    } catch (e) {
      setStatus(errorText(e));
    } finally {
      setLoadingModels(false);
    }
  }, [setStatus]);

  return { openCodeModels, authSummary, loggedIn, loadingModels, loadOpenCodeInfo };
}

function useModelSave(openCodeModel: string, onModelChange: (model: string) => void, setStatus: SetStatus) {
  const savedModelRef = useRef(openCodeModel);
  const inFlightSaveRef = useRef(false);
  const inFlightModelRef = useRef<string | null>(null);
  const queuedModelRef = useRef<string | null>(null);
  const markSaved = useCallback((model: string) => { savedModelRef.current = model; }, []);

  const saveModel = async (nextModel: string) => {
    onModelChange(nextModel);
    const h = settingsHost();
    if (!h?.SaveSettings) return;
    if (inFlightSaveRef.current) {
      queuedModelRef.current = nextModel;
      return;
    }
    inFlightSaveRef.current = true;
    let target: string | null = nextModel;
    try {
      while (target !== null) {
        const current = target;
        inFlightModelRef.current = current;
        queuedModelRef.current = null;
        try {
          const reply = await h.SaveSettings(JSON.stringify({ OpenCodeModel: current }));
          if (typeof reply === 'string' && /^(Save failed|Invalid )/i.test(reply)) {
            setStatus(reply);
          } else {
            savedModelRef.current = current;
            setStatus(current ? `Model set to ${current}` : 'Model reset to OpenCode default');
          }
        } catch (e) {
          setStatus('Save failed: ' + errorText(e));
        }
        target = queuedModelRef.current;
      }
    } finally {
      inFlightSaveRef.current = false;
      inFlightModelRef.current = null;
    }
  };

  const saveModelIfChanged = (nextModel: string) => {
    if (!inFlightSaveRef.current && nextModel === savedModelRef.current) return;
    if (inFlightSaveRef.current && queuedModelRef.current === null && nextModel === inFlightModelRef.current) return;
    void saveModel(nextModel);
  };

  return { markSaved, saveModel, saveModelIfChanged };
}

function useOpenCodeCard(
  openCodeModel: string,
  onModelChange: (model: string) => void,
  onSettingsErrorChange?: (hasError: boolean) => void,
) {
  const [openCodePath, setOpenCodePath] = useState('');
  const [status, setStatus] = useState('');
  const [settingsError, setSettingsError] = useState('');
  const [installingMcp, setInstallingMcp] = useState(false);
  const { openCodeModels, authSummary, loggedIn, loadingModels, loadOpenCodeInfo } = useOpenCodeInfo(setStatus);
  const { markSaved, saveModel, saveModelIfChanged } = useModelSave(openCodeModel, onModelChange, setStatus);

  const applyLoadedSettings = useCallback(async (loaded: { path: string; model: string }) => {
    setSettingsError('');
    onSettingsErrorChange?.(false);
    setOpenCodePath(loaded.path);
    markSaved(loaded.model);
    onModelChange(loaded.model);
    await loadOpenCodeInfo(loaded.path);
  }, [loadOpenCodeInfo, onModelChange, onSettingsErrorChange, markSaved]);

  const reportSettingsFailure = useCallback((err: unknown) => {
    const msg = 'Could not load settings: ' + errorText(err);
    setSettingsError(msg);
    onSettingsErrorChange?.(true);
    setStatus(msg);
  }, [onSettingsErrorChange]);

  const loadFromSettings = useCallback(async () => {
    try {
      const loaded = await readOpenCodeSettings();
      if (loaded) await applyLoadedSettings(loaded);
    } catch (e) {
      reportSettingsFailure(e);
    }
  }, [applyLoadedSettings, reportSettingsFailure]);

  useEffect(() => {
    let cancelled = false;
    (async () => {
      try {
        const loaded = await readOpenCodeSettings();
        if (!cancelled && loaded) await applyLoadedSettings(loaded);
      } catch (e) {
        if (!cancelled) reportSettingsFailure(e);
      }
    })();
    return () => { cancelled = true; };
  }, [applyLoadedSettings, reportSettingsFailure]);

  const signInOpenCode = async () => {
    const h = settingsHost();
    if (!h?.LoginOpenCode) return;
    setStatus('Opening OpenCode login terminal…');
    try {
      const res = JSON.parse(await h.LoginOpenCode(openCodePath)) as { message?: string };
      setStatus(res.message || 'Opened OpenCode login.');
    } catch (e) {
      setStatus(errorText(e));
    }
  };

  const installOpenCodeMcp = async () => {
    const h = settingsHost();
    if (!h?.InstallOpenCodeMcp) {
      setStatus('Auto-install is unavailable here — use Copy OpenCode config instead.');
      return;
    }
    setInstallingMcp(true);
    setStatus('Configuring OpenCode MCP…');
    try {
      const res = JSON.parse(await h.InstallOpenCodeMcp(openCodeModel, 'attach')) as { ok?: boolean; message?: string };
      setStatus(res.message || (res.ok ? 'Installed fo4editor MCP in OpenCode.' : 'Could not install OpenCode MCP.'));
    } catch (e) {
      setStatus('Install failed: ' + errorText(e));
    } finally {
      setInstallingMcp(false);
    }
  };

  return {
    openCodePath, openCodeModels, authSummary, loggedIn, status, settingsError,
    loadingModels, installingMcp, loadFromSettings, signInOpenCode, saveModel,
    saveModelIfChanged, installOpenCodeMcp,
  };
}

export default function OpenCodeCard({ openCodeModel, onModelChange, onSettingsErrorChange }: OpenCodeCardProps) {
  const host = settingsHost();
  const hasOpenCodeHost = Boolean(
    host?.OpenCodeAuthStatus || host?.ListOpenCodeModels || host?.LoginOpenCode || host?.InstallOpenCodeMcp,
  );
  const state = useOpenCodeCard(openCodeModel, onModelChange, onSettingsErrorChange);
  if (!hasOpenCodeHost) return null;

  const isCustomModel = Boolean(openCodeModel) && !state.openCodeModels.includes(openCodeModel);

  return (
    <div className="chat-native-card">
      <div className="chat-native-card-title">
        <LogIn size={13} /> OpenCode Login &amp; Model
      </div>
      <div className="chat-native-note">
        {state.authSummary ? `${state.loggedIn ? '✓ ' : ''}${state.authSummary}` : 'Checking OpenCode sign-in…'}
      </div>
      <div style={{ display: 'flex', gap: 6, flexWrap: 'wrap' }}>
        <button type="button" className="chat-native-action" onClick={() => void state.signInOpenCode()}>
          <LogIn size={13} /> {state.loggedIn ? 'Switch / Add Provider' : 'Sign in with OpenCode'}
        </button>
        <button
          type="button"
          className="chat-native-action"
          onClick={() => void state.installOpenCodeMcp()}
          disabled={state.installingMcp}
        >
          <Wrench size={13} /> {state.installingMcp ? 'Installing…' : 'Install MCP in OpenCode'}
        </button>
        <button
          type="button"
          className="chat-native-action"
          onClick={() => void state.loadFromSettings()}
          disabled={state.loadingModels}
        >
          <RefreshCw size={13} /> {state.loadingModels ? 'Refreshing…' : state.settingsError ? 'Retry settings' : 'Refresh'}
        </button>
      </div>
      <label style={{ display: 'flex', flexDirection: 'column', gap: 4, fontSize: 12 }}>
        <span>Model for Chat &amp; MCP</span>
        {state.openCodeModels.length > 0 ? (
          <select
            value={openCodeModel}
            onChange={e => void state.saveModel(e.target.value)}
          >
            <option value="">Default OpenCode model</option>
            {isCustomModel && <option value={openCodeModel}>{openCodeModel} (custom)</option>}
            {state.openCodeModels.map(id => <option key={id} value={id}>{id}</option>)}
          </select>
        ) : (
          <input
            value={openCodeModel}
            onChange={e => onModelChange(e.target.value)}
            onBlur={e => state.saveModelIfChanged(e.target.value)}
            placeholder="provider/model (e.g. anthropic/claude-sonnet-4-5)"
          />
        )}
      </label>
      {state.status && <div className="chat-native-note">{state.status}</div>}
    </div>
  );
}
