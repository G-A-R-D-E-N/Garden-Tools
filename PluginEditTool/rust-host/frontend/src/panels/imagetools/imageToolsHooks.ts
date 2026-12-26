import { useRef, useState } from 'react';

const PREFIX = 'imagetools.';

export function useStored(key: string, fallback = ''): [string, (value: string) => void] {
  const [value, setValue] = useState(() => localStorage.getItem(PREFIX + key) ?? fallback);
  const store = (next: string) => {
    setValue(next);
    localStorage.setItem(PREFIX + key, next);
  };
  return [value, store];
}

export function useImageTask<T>() {
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [result, setResult] = useState<T | null>(null);
  const ticket = useRef(0);

  const run = async (work: () => Promise<T>): Promise<T | undefined> => {
    const mine = ++ticket.current;
    setBusy(true);
    setError('');
    try {
      const value = await work();
      if (mine !== ticket.current) return undefined;
      setResult(value);
      return value;
    } catch (e) {
      if (mine === ticket.current) {
        setResult(null);
        setError(e instanceof Error ? e.message : String(e));
      }
      return undefined;
    } finally {
      if (mine === ticket.current) setBusy(false);
    }
  };

  const reset = () => {
    ticket.current += 1;
    setBusy(false);
    setError('');
    setResult(null);
  };

  return { busy, error, result, run, reset };
}
