import { useCallback, useEffect, useRef, useState } from 'react';
import type { Backend, Dependency, HistoryEntry, RecordProblem, RefByEntry } from '../../core/backend';
import { subscribePluginChanged } from '../plugin/pluginChangedBus';
import { back } from './recordActions';

interface Lazy { refBy?: RefByEntry[]; deps?: Dependency[]; refByError?: string; depsError?: string }
type LazyKind = 'refBy' | 'deps';

const message = (e: unknown) => e instanceof Error ? e.message : String(e);

interface HostRefHit { formKey?: string; plugin?: string; sourcePlugin?: string | null; editorId?: string | null; signature?: string | null }

/** The Rust host lists one hit per link; the tab wants one entry per referencing record. */
export function refEntries(reply: (RefByEntry & HostRefHit)[]): RefByEntry[] {
  if (!reply[0]?.formKey) return reply;
  const entries = new Map<string, RefByEntry>();
  for (const hit of reply) {
    const Plugin = hit.sourcePlugin || hit.plugin || '';
    const FormKey = hit.formKey ?? '';
    const key = `${Plugin}|${FormKey}`;
    const Refs = (entries.get(key)?.Refs ?? 0) + 1;
    entries.set(key, { Plugin, FormKey, EditorID: hit.editorId ?? '', Type: hit.signature ?? '', Refs });
  }
  return [...entries.values()];
}

async function lazyPatch(b: Backend, want: LazyKind, formKey: string): Promise<Lazy> {
  try {
    const raw = await (want === 'refBy' ? (b.GetUseInfo ?? b.GetReferencedBy).call(b, formKey) : b.GetDependencies(formKey));
    const reply = JSON.parse(raw);
    return { [want]: want === 'refBy' ? refEntries(reply) : reply, [`${want}Error`]: undefined };
  } catch (e) {
    return { [want]: [], [`${want}Error`]: message(e) };
  }
}

function useProblemsAndHistory(formKey: string) {
  const [prevKey, setPrevKey] = useState(formKey);
  const [problems, setProblems] = useState<RecordProblem[] | null>(null);
  const [history, setHistory] = useState<HistoryEntry[] | null>(null);
  const [errors, setErrors] = useState<Record<string, string>>({});
  const loadSeq = useRef(0);

  if (prevKey !== formKey) {
    setPrevKey(formKey);
    setProblems(null); setHistory(null); setErrors({});
  }

  useEffect(() => {
    const b = back();
    if (!b) return;
    const mine = ++loadSeq.current;
    const live = () => mine === loadSeq.current;
    const load = async <T,>(k: string, call: () => Promise<string>, set: (rows: T[]) => void) => {
      try {
        const raw = await call();
        if (live()) set(JSON.parse(raw));
      } catch (e) {
        if (!live()) return;
        set([]);
        setErrors(prev => ({ ...prev, [k]: message(e) }));
      }
    };
    void load('history', () => b.GetHistory(formKey), setHistory);
    void load('problems', () => b.GetProblems(formKey), setProblems);
  }, [formKey]);

  return { problems, history, errors };
}

export function useRecordScans(formKey: string, tab: string, revision: object) {
  const { problems, history, errors } = useProblemsAndHistory(formKey);
  const [prevKey, setPrevKey] = useState(formKey);
  const [prevRevision, setPrevRevision] = useState(revision);
  const [lazy, setLazy] = useState<Record<string, Lazy>>({});
  const inFlight = useRef(new Set<string>());
  const gen = useRef<Record<string, number>>({});

  if (prevKey !== formKey) {
    setPrevKey(formKey);
    setLazy({});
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
    void lazyPatch(b, want, formKey).then(patch => {
      put(patch);
      if (live()) inFlight.current.delete(flight);
    });
  }, [formKey, want, lazy, revision]);

  const scans = lazy[formKey] ?? {};
  return {
    problems, history,
    refBy: scans.refBy ?? null, deps: scans.deps ?? null,
    errors: { ...errors, refBy: scans.refByError, deps: scans.depsError } as Record<string, string | undefined>,
    invalidate,
  };
}
