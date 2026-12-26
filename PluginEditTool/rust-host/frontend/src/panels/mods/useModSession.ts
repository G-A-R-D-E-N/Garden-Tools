import { useRef, useState } from 'react';
import { errorText } from '../../core/errors';
import type { ModInstanceState, ModsHost } from '../../core/hosts/mods';

const INSTANCE_KEY = 'fo4ide.mods.instance';

export interface Notice {
  text: string;
  warnings: string[];
}

export function browseFolder(set: (value: string) => void, onError?: (message: string) => void): void {
  void window.chrome?.webview?.hostObjects?.settings?.BrowseFolder('Select folder', '')
    .then(value => { if (value) set(value); }, error => { onError?.(errorText(error)); });
}

export function useModSession(host: ModsHost) {
  const [instanceInput, setInstanceInput] = useState(() => localStorage.getItem(INSTANCE_KEY) ?? '');
  const [state, setState] = useState<ModInstanceState | null>(null);
  const [problem, setProblem] = useState('');
  const [notice, setNotice] = useState<Notice | null>(null);
  const [busy, setBusy] = useState(false);
  const activeCount = useRef(0);

  const load = async (instance: string, profile: string) => {
    const next = await host.ReadInstance(instance, profile);
    localStorage.setItem(INSTANCE_KEY, instance);
    setState(next);
  };

  const attempt = async (action: () => Promise<Notice | void>) => {
    activeCount.current += 1;
    setBusy(true);
    setProblem('');
    setNotice(null);
    try {
      const result = await action();
      if (result) setNotice(result);
    } catch (error) {
      setProblem(errorText(error));
    } finally {
      activeCount.current -= 1;
      if (activeCount.current === 0) setBusy(false);
    }
  };

  const open = () => attempt(() => load(instanceInput.trim(), ''));

  const create = (gamePath: string) => attempt(async () => {
    await host.CreateInstance(instanceInput.trim(), gamePath.trim());
    await load(instanceInput.trim(), '');
  });

  /** Runs one change against the open instance and re-reads it, also after a failure. */
  const change = (action: (open: ModInstanceState) => Promise<Notice | void>, profile?: string) =>
    attempt(async () => {
      if (!state) return;
      const reload = (override?: string) => load(state.instanceDir, override ?? profile ?? state.profile);
      let result: Notice | void;
      try {
        result = await action(state);
      } catch (error) {
        await reload('').catch(() => undefined);
        throw error;
      }
      try {
        await reload();
      } catch (error) {
        if (!result) throw error;
        return { ...result, warnings: [...result.warnings, `The instance could not be re-read: ${errorText(error)}`] };
      }
      return result;
    });

  return { host, instanceInput, setInstanceInput, state, problem, notice, busy, open, create, change, attempt };
}

export type ModSession = ReturnType<typeof useModSession>;
