import { useState } from 'react';
import { messageOf } from '../hkxPanelParsing';

export function usePackTask() {
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);

  const run = async (action: () => Promise<void>, clear?: () => void, explain: (e: unknown) => string = messageOf) => {
    setBusy(true);
    setError('');
    try {
      await action();
    } catch (e) {
      clear?.();
      setError(explain(e));
      setNotice('');
    } finally {
      setBusy(false);
    }
  };

  const load = <T>(read: () => Promise<T>, store: (value: T | null) => void, describe: (value: T) => string) =>
    run(async () => {
      const found = await read();
      store(found);
      setNotice(describe(found));
    }, () => store(null));

  return { notice, error, busy, setNotice, setError, run, load };
}

export type PackTask = ReturnType<typeof usePackTask>;
