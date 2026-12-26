import { useEffect, useRef, useState } from 'react';
import type { getMasters } from '../../core/backend';
import { errorText } from '../../core/errors';
import { parseMasters, type MasterHeader } from './useMasterHeader';

const pendingWrites = new Map<string, Promise<unknown>>();

export function trackWrite<T>(plugin: string, write: Promise<T>) {
  const settled: Promise<unknown> = Promise.allSettled([pendingWrites.get(plugin), write]).then(() => {
    if (pendingWrites.get(plugin) === settled) pendingWrites.delete(plugin);
  });
  pendingWrites.set(plugin, settled);
  return write;
}

export async function listAfterWrites(masters: NonNullable<ReturnType<typeof getMasters>>, plugin: string) {
  while (pendingWrites.has(plugin)) await pendingWrites.get(plugin);
  return masters.List(plugin);
}

export function useMasterStatus() {
  const [busy, setBusy] = useState(false);
  const [result, setResult] = useState('');
  const [log, setLog] = useState<string[]>([]);
  const [error, setError] = useState('');
  const appendLog = (line: string) =>
    setLog(prev => [`[${new Date().toLocaleTimeString()}] ${line}`, ...prev].slice(0, 200));
  return { busy, setBusy, result, setResult, log, appendLog, clearLog: () => setLog([]), error, setError };
}

export type MasterStatus = ReturnType<typeof useMasterStatus>;

interface Options {
  masters: ReturnType<typeof getMasters>;
  embedded: boolean;
  initialPlugin?: string;
  header: MasterHeader;
  status: MasterStatus;
}

export function useMastersSources({ masters, embedded, initialPlugin, header, status }: Options) {
  const [plugins, setPlugins] = useState<string[]>([]);
  const loadSeqRef = useRef(0);
  const { setError, setResult } = status;
  const { adopt, setRows, setStaged } = header;

  useEffect(() => {
    if (!masters || embedded) return;
    masters.GetPlugins()
      .then(raw => setPlugins(JSON.parse(raw) as string[]))
      .catch(e => { setPlugins([]); setError('Could not list plugins: ' + errorText(e)); });
  }, [masters, embedded, setError]);

  useEffect(() => {
    if (!embedded || !masters || !initialPlugin) return;
    const mySeq = ++loadSeqRef.current;
    let cancelled = false;
    void (async () => {
      try {
        const raw = await listAfterWrites(masters, initialPlugin);
        if (cancelled || loadSeqRef.current !== mySeq) return;
        setStaged(false);
        adopt(parseMasters(raw));
        setError('');
        setResult('');
      } catch (e) {
        if (cancelled || loadSeqRef.current !== mySeq) return;
        setRows(null);
        setError('Could not load masters: ' + (e instanceof Error ? e.message : String(e)));
      }
    })();
    return () => { cancelled = true; };
  }, [embedded, masters, initialPlugin, adopt, setRows, setStaged, setError, setResult]);

  return { plugins, loadSeqRef };
}
