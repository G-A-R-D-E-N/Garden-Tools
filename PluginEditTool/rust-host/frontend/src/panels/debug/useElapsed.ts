import { useEffect, useState } from 'react';

export function useElapsed(activeRunKey: string): number {
  const [elapsed, setElapsed] = useState<{ key: string; sec: number }>({ key: '', sec: 0 });

  useEffect(() => {
    if (!activeRunKey) return;
    const startedAt = Date.now();
    const timer = setInterval(() => {
      setElapsed({ key: activeRunKey, sec: Math.max(0, Math.floor((Date.now() - startedAt) / 1000)) });
    }, 1000);
    return () => clearInterval(timer);
  }, [activeRunKey]);

  return activeRunKey && elapsed.key === activeRunKey ? elapsed.sec : 0;
}
