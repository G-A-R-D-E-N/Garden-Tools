import { useCallback, useEffect, useRef, useState } from 'react';
import {
  cancelRun, debugChecksEnabled, defaultTier, loadList, loadStatus, loadTests, startRun,
  type CheckBox, type CheckList, type DebugStatus, type RunKind, type TestList,
} from './debugChecksClient';
import { errorText } from '../../core/errors';

function useCheckStatus() {
  const [status, setStatus] = useState<DebugStatus | null>(null);
  const [pollError, setPollError] = useState('');
  const [polling, setPolling] = useState(false);
  const [now, setNow] = useState(() => Date.now());
  const pollSeq = useRef(0);

  const poll = useCallback(async () => {
    const seq = ++pollSeq.current;
    try {
      const next = await loadStatus();
      if (seq === pollSeq.current) {
        setStatus(next);
        setNow(Date.now());
        setPolling(false);
        setPollError('');
      }
    } catch (e) {
      if (seq === pollSeq.current) {
        setPollError(errorText(e));
        setPolling(true);
      }
    }
  }, []);

  return { status, pollError, polling, setPolling, now, poll };
}

function useCheckList() {
  const [list, setList] = useState<CheckList | null>(null);
  const [tiers, setTiers] = useState<Record<string, string>>({});
  const [listError, setListError] = useState('');

  const refreshList = useCallback(async () => {
    try {
      const next = await loadList();
      setList(next);
      setTiers(prev => Object.fromEntries(next.boxes.map(box => [box.id, prev[box.id] ?? defaultTier(box)])));
      setListError('');
    } catch (e) {
      setListError(errorText(e));
    }
  }, []);

  const tierFor = (box: CheckBox) => tiers[box.id] ?? defaultTier(box);

  return { list, setTiers, listError, refreshList, tierFor };
}

export function useDebugChecks(pollMs: number) {
  const [enabled, setEnabled] = useState<boolean | null>(null);
  const [open, setOpen] = useState<Record<string, boolean>>({});
  const [error, setError] = useState('');
  const [baseRef, setBaseRef] = useState('');
  const [testLists, setTestLists] = useState<Record<string, TestList>>({});
  const { status, pollError, polling, setPolling, now, poll } = useCheckStatus();
  const { list, setTiers, listError, refreshList, tierFor } = useCheckList();

  const run = status?.run ?? null;
  const active = run?.active === true;
  const off = enabled === false;

  useEffect(() => {
    let alive = true;
    void debugChecksEnabled().then(on => {
      if (!alive) return;
      setEnabled(on);
      if (on) {
        void refreshList();
        void poll();
      }
    });
    return () => { alive = false; };
  }, [refreshList, poll]);

  useEffect(() => {
    if (!active && !polling) return;
    const timer = setInterval(() => { void poll(); }, pollMs);
    return () => clearInterval(timer);
  }, [active, polling, poll, pollMs]);

  const wasActive = useRef(false);
  useEffect(() => {
    if (wasActive.current && !active) void refreshList();
    wasActive.current = active;
  }, [active, refreshList]);

  const start = async (kind: RunKind, box = '', tier = '', test = '', base = '') => {
    setError('');
    try {
      await startRun(kind, box, tier, test, base);
    } catch (e) {
      setError(errorText(e));
      return;
    }
    setPolling(true);
    await poll();
  };

  const cancel = async () => {
    try {
      await cancelRun();
      await poll();
    } catch (e) {
      setError(errorText(e));
    }
  };

  const showTests = async (box: CheckBox) => {
    setOpen(prev => ({ ...prev, [box.id]: true }));
    try {
      const next = await loadTests(box.id, tierFor(box));
      setTestLists(prev => ({ ...prev, [box.id]: next }));
    } catch (e) {
      setError(errorText(e));
    }
  };

  return {
    enabled, list, status, run, active, off, canRun: !off && !active && enabled === true,
    error, listError, pollError, now, baseRef, setBaseRef, open, setOpen, testLists, tierFor, setTiers,
    start, cancel, showTests, refreshList,
  };
}

export type DebugChecks = ReturnType<typeof useDebugChecks>;
