import { useState } from 'react';
import type { HkxHost } from '../../../core/backend';
import type { HkxChainSources } from '../skeleton/hkxChainClient';
import {
  describeCrash, describeDiff, describeModlist, describeSweep, readCrashSubgraph, readModlistScan, readSubgraphDiff, readSubgraphSweep,
  type HkxCrashSubgraph, type HkxModlistScan, type HkxSubgraphDiff, type HkxSubgraphSweep,
} from './hkxSweepClient';

export type SweepMode = 'sweep' | 'diff' | 'crash' | 'modlist';
export type ScanMode = 'characters' | 'clips';
export type SweepOutcome =
  | { mode: 'sweep'; value: HkxSubgraphSweep }
  | { mode: 'diff'; value: HkxSubgraphDiff }
  | { mode: 'crash'; value: HkxCrashSubgraph }
  | { mode: 'modlist'; value: HkxModlistScan };

interface SweepRequest {
  mode: SweepMode;
  scanMode: ScanMode;
  sources: HkxChainSources;
  logPath: string;
  logText: string;
}

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

async function sweepRequest(host: HkxHost, { mode, scanMode, sources, logPath, logText }: SweepRequest): Promise<{ result: SweepOutcome; notice: string }> {
  if (mode === 'sweep') {
    const value = await readSubgraphSweep(host, sources);
    return { result: { mode, value }, notice: describeSweep(value) };
  }
  if (mode === 'diff') {
    const value = await readSubgraphDiff(host, sources);
    return { result: { mode, value }, notice: describeDiff(value) };
  }
  if (mode === 'crash') {
    const value = await readCrashSubgraph(host, logPath.trim(), logText, sources);
    return { result: { mode, value }, notice: describeCrash(value) };
  }
  const value = await readModlistScan(host, scanMode, sources);
  return { result: { mode, value }, notice: describeModlist(value) };
}

export function useSweepRun(host: HkxHost | undefined) {
  const [result, setResult] = useState<SweepOutcome | null>(null);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);

  const clear = () => {
    setNotice('');
    setError('');
    setResult(null);
  };

  const run = async (request: SweepRequest) => {
    if (!host) return;
    setBusy(true);
    clear();
    try {
      const found = await sweepRequest(host, request);
      setResult(found.result);
      setNotice(found.notice);
    } catch (e) {
      setNotice('');
      setError(messageOf(e));
    } finally {
      setBusy(false);
    }
  };

  return { result, notice, error, busy, clear, run };
}
