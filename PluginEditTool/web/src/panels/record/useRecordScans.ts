import { useCallback, useEffect, useRef, useState } from 'react';
import type { Dependency, HistoryEntry, RecordProblem, RefByEntry } from '../../core/backend';
import { subscribePluginChanged } from '../plugin/pluginChangedBus';
import { back } from './recordActions';

interface Lazy { refBy?: RefByEntry[]; deps?: Dependency[]; refByError?: string; depsError?: string }
type LazyKind = 'refBy' | 'deps';

const message = (e: unknown) => e instanceof Error ? e.message : String(e);

export function useRecordScans(formKey: string, tab: string, revision: object) {
  const [prevKey, setPrevKey] = useState(formKey);
  const [prevRevision, setPrevRevision] = useState(revision);
  const [problems, setProblems] = useState<RecordProblem[] | null>(null);
  const [history, setHistory] = useState<HistoryEntry[] | null>(null);
  const [errors, setErrors] = useState<Record<string, string>>({});
  const [lazy, setLazy] = useState<Record<string, Lazy>>({});
  const loadSeq = useRef(0);
  const inFlight = useRef(new Set<string>());
  const gen = useRef<Record<string, number>>({});

  if (prevKey !== formKey) {
    setPrevKey(formKey);
    setProblems(null); setHistory(null); setErrors({}); setLazy({});
  }
  if (prevRevision !== revision) {
    setPrevRevision(revision);
    setLazy({});
  }

  const invalidate = useCallback(() => {
    gen.current[formKey] = (gen.current[formKey] ?? 0) + 1;
    inFlight.current.delete(`${formKey}|refBy`);
    inFlight.current.delete(`${formKey}|deps`);
    setLazy({});
  }, [formKey]);

  useEffect(() => subscribePluginChanged(invalidate), [invalidate]);
  useEffect(() => () => {
    gen.current[formKey] = (gen.current[formKey] ?? 0) + 1;
    inFlight.current.delete(`${formKey}|refBy`);
    inFlight.current.delete(`${formKey}|deps`);
  }, [formKey, revision]);

  useEffect(() => {
    const b = back();
    if (!b) return;
    const mine = ++loadSeq.current;
    const live = () => mine === loadSeq.current;
    (async () => {
      const fail = (k: string, e: unknown) => { if (live()) setErrors(prev => ({ ...prev, [k]: message(e) })); };
      try { const raw = await b.GetProblems(formKey); if (live()) setProblems(JSON.parse(raw)); }
      catch (e) { if (live()) setProblems([]); fail('problems', e); }
      try { const raw = await b.GetHistory(formKey); if (live()) setHistory(JSON.parse(raw)); }
      catch (e) { if (live()) setHistory([]); fail('history', e); }
    })();
  }, [formKey]);

  const want: LazyKind | null = tab === 'references' ? 'refBy' : tab === 'dependencies' ? 'deps' : null;
  useEffect(() => {
    const b = back();
    if (!b || !want || lazy[formKey]?.[want]) return;
    const flight = `${formKey}|${want}`;
    if (inFlight.current.has(flight)) return;
    inFlight.current.add(flight);
    const mine = gen.current[formKey] ?? 0;
    const live = () => (gen.current[formKey] ?? 0) === mine;
    const put = (patch: Lazy) => {
      if (live()) setLazy(prev => ({ ...prev, [formKey]: { ...prev[formKey], ...patch } }));
    };
    (async () => {
      try {
        const raw = await (want === 'refBy' ? (b.GetUseInfo ?? b.GetReferencedBy).call(b, formKey) : b.GetDependencies(formKey));
        put({ [want]: JSON.parse(raw), [`${want}Error`]: undefined });
      } catch (e) {
        put({ [want]: [], [`${want}Error`]: message(e) });
      } finally {
        if (live()) inFlight.current.delete(flight);
      }
    })();
  }, [formKey, want, lazy, revision]);

  const scans = lazy[formKey] ?? {};
  return {
    problems, history,
    refBy: scans.refBy ?? null, deps: scans.deps ?? null,
    errors: { ...errors, refBy: scans.refByError, deps: scans.depsError } as Record<string, string | undefined>,
    invalidate,
  };
}
