import { useCallback, useState } from 'react';
import { bridgeErrorText } from '../../core/errors';

export function useStored(key: string, fallback: string): [string, (next: string) => void] {
  const [value, setValue] = useState(() => localStorage.getItem('voice.' + key) ?? fallback);
  const set = useCallback((next: string) => {
    setValue(next);
    localStorage.setItem('voice.' + key, next);
  }, [key]);
  return [value, set];
}

export interface Status { ok: boolean; text: string }

export function useTask() {
  const [busy, setBusy] = useState(false);
  const [status, setStatus] = useState<Status | null>(null);
  const run = useCallback(async (work: () => Promise<string | void>) => {
    setBusy(true);
    setStatus(null);
    try {
      const text = await work();
      if (text) setStatus({ ok: true, text });
    } catch (e) {
      setStatus({ ok: false, text: bridgeErrorText(e) });
    } finally {
      setBusy(false);
    }
  }, []);
  return { busy, status, setStatus, run };
}
