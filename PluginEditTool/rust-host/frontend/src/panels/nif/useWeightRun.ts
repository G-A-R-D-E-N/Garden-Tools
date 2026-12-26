import { useEffect, useState } from 'react';
import { message, type SkinToolProps } from './skinToolsShared';

export function useWeightRun({ appendLog, onSaved, onBusyChange }: SkinToolProps) {
  const [busy, setBusy] = useState(false);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');

  useEffect(() => { onBusyChange?.(busy); }, [busy, onBusyChange]);

  const run = async (work: () => Promise<void>) => {
    if (busy) return;
    setBusy(true);
    setError('');
    try {
      await work();
    } catch (e) {
      setError(message(e));
      appendLog(`✗ weight tools -- ${message(e)}`);
    } finally {
      setBusy(false);
    }
  };

  const finish = (saved: string, text: string) => {
    setNotice(text);
    appendLog(`${saved === '' ? '•' : '✓'} ${text}`);
    if (saved !== '') onSaved(saved);
  };

  return { busy, notice, setNotice, error, run, finish };
}
