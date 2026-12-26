import { useCallback, useEffect, useRef, useState } from 'react';
import { getBackend, getPapyrus } from '../../core/backend';
import { errorText } from '../../core/errors';
import { unavailableReason } from '../../core/unportedMethods';
import { parseFindAnswer, type FindAnswer, type FindRecordHit, type FindSourceHit } from './findText';

export interface FindTextState {
  text: string;
  running: boolean;
  stopped: boolean;
  records: FindAnswer<FindRecordHit> | null;
  sources: FindAnswer<FindSourceHit> | null;
}

const IDLE: FindTextState = { text: '', running: false, stopped: false, records: null, sources: null };

// Invariant: ids must only grow, even across a page reload; a host cancel for id N covers every id up to N, so seed from the clock.
let lastSearchId = Date.now();

async function ask<T>(call: (() => Promise<string>) | undefined, missing: string): Promise<FindAnswer<T>> {
  if (!call) return { hits: [], truncated: false, cancelled: false, error: missing };
  try {
    return parseFindAnswer<T>(await call());
  } catch (error) {
    return { hits: [], truncated: false, cancelled: false, error: errorText(error) };
  }
}

export function useFindText() {
  const [state, setState] = useState<FindTextState>(IDLE);
  const current = useRef(0);

  const stopCurrent = useCallback(() => {
    const id = current.current;
    if (id === 0) return;
    void getBackend()?.CancelFindText?.(id)?.catch(() => undefined);
    void getPapyrus()?.CancelFindText?.(id)?.catch(() => undefined);
  }, []);

  const cancel = useCallback(() => {
    stopCurrent();
    setState(prev => (prev.running ? { ...prev, stopped: true } : prev));
  }, [stopCurrent]);

  const start = useCallback(async (raw: string) => {
    const text = raw.trim();
    if (!text) return;
    stopCurrent();
    const id = ++lastSearchId;
    current.current = id;
    setState({ text, running: true, stopped: false, records: null, sources: null });
    const mine = () => current.current === id;
    const backend = getBackend();
    const papyrus = getPapyrus();
    const findRecords = backend?.FindText?.bind(backend);
    const findSources = papyrus?.FindText?.bind(papyrus);
    const records = ask<FindRecordHit>(findRecords && (() => findRecords(text, id)),
      unavailableReason('backend', 'FindText') ?? 'Load a plugin or game first to search records.')
      .then(answer => { if (mine()) setState(prev => ({ ...prev, records: answer })); });
    const sources = ask<FindSourceHit>(findSources && (() => findSources(text, id, undefined, localStorage.getItem('papyrus.imports') ?? undefined)), 'Papyrus sources are not available.')
      .then(answer => { if (mine()) setState(prev => ({ ...prev, sources: answer })); });
    await Promise.all([records, sources]);
    if (mine()) setState(prev => ({ ...prev, running: false }));
  }, [stopCurrent]);

  useEffect(() => stopCurrent, [stopCurrent]);

  return { state, start, cancel };
}
