import { useState } from 'react';
import type { HkxHost } from '../../../core/backend';
import {
  describeChain, describeCheck, describeSubgraphId, readProjectChain, readProjectCheck, readSubgraphId,
  type HkxChainSources, type HkxProjectChain, type HkxProjectCheck, type HkxSubgraphIdReply,
} from './hkxChainClient';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

interface ChainRequest {
  host?: HkxHost;
  hkxPath: string;
  sources: HkxChainSources;
  limit: string;
  subgraphId: string;
}

export function useChainRequests({ host, hkxPath, sources, limit, subgraphId }: ChainRequest) {
  const [chain, setChain] = useState<HkxProjectChain | null>(null);
  const [check, setCheck] = useState<HkxProjectCheck | null>(null);
  const [subgraph, setSubgraph] = useState<HkxSubgraphIdReply | null>(null);
  const [reportText, setReportText] = useState('');
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);

  const run = async (work: () => Promise<string>, clear: () => void) => {
    if (!host) return;
    setBusy(true);
    setError('');
    clear();
    try {
      setNotice(await work());
    } catch (e) {
      setNotice('');
      setError(messageOf(e));
    } finally {
      setBusy(false);
    }
  };

  const followChain = () => run(async () => {
    const found = await readProjectChain(host!, hkxPath.trim(), sources);
    setChain(found);
    return describeChain(found);
  }, () => { setChain(null); setCheck(null); });

  const checkProject = (format?: 'csv' | 'html') => {
    const count = Number(limit.trim());
    if (!Number.isInteger(count) || count < 1) {
      setError('limit must be a whole number of at least 1');
      return Promise.resolve();
    }
    return run(async () => {
      const found = await readProjectCheck(host!, hkxPath.trim(), sources, count, format);
      setCheck(found);
      setReportText(found.rendered ?? '');
      return describeCheck(found);
    }, () => { setChain(null); setCheck(null); setReportText(''); });
  };

  const readId = () => run(async () => {
    const found = await readSubgraphId(host!, subgraphId.trim(), sources);
    setSubgraph(found);
    return describeSubgraphId(found);
  }, () => setSubgraph(null));

  return { chain, check, subgraph, reportText, notice, error, busy, followChain, checkProject, readId };
}
