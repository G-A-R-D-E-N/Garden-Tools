import { useCallback, useEffect, useRef, useState } from 'react';
import type { Creation, CreationsHost, DraftKindId, DraftTemplates } from '../../core/hosts/creations';

export type RunHostCall = (work: () => Promise<string | void>) => Promise<void>;

export function useHostCall() {
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [notice, setNotice] = useState('');

  const run: RunHostCall = useCallback(async work => {
    setBusy(true);
    setError('');
    setNotice('');
    try {
      setNotice((await work()) ?? '');
    } catch (e) {
      setError(e instanceof Error ? e.message : String(e));
    } finally {
      setBusy(false);
    }
  }, []);

  return { busy, error, setError, notice, run };
}

export function useListing(host: CreationsHost | undefined, run: RunHostCall) {
  const [items, setItems] = useState<Creation[]>([]);
  const [page, setPage] = useState(0);
  const [hasMore, setHasMore] = useState(false);
  const [picked, setPicked] = useState<ReadonlySet<string>>(new Set<string>());

  const fetchPage = (next: number) => run(async () => {
    if (!host) return;
    const reply = await host.FetchListing(next);
    setItems(current => {
      if (next === 1) return reply.items;
      const known = new Set(current.map(item => item.id));
      return [...current, ...reply.items.filter(item => !known.has(item.id))];
    });
    if (next === 1) setPicked(new Set<string>());
    setPage(next);
    setHasMore(reply.hasMore);
    return reply.cached ? 'Showing a listing page fetched in the last five minutes.' : '';
  });

  const toggle = (id: string) => setPicked(current => {
    const next = new Set(current);
    if (!next.delete(id)) next.add(id);
    return next;
  });

  return {
    items,
    page,
    hasMore,
    picked,
    toggle,
    fetchFirst: () => fetchPage(1),
    fetchMore: () => fetchPage(page + 1),
  };
}

export function useCutoff(host: CreationsHost | undefined, setError: (message: string) => void) {
  const [since, setSince] = useState('');
  const edited = useRef(false);
  const writes = useRef<Promise<unknown>>(Promise.resolve());

  useEffect(() => {
    let live = true;
    host?.GetCutoff()
      .then(stored => { if (live && !edited.current) setSince(stored); })
      .catch((e: unknown) => { if (live) setError(e instanceof Error ? e.message : String(e)); });
    return () => { live = false; };
  }, [host, setError]);

  const change = (value: string) => {
    edited.current = true;
    setSince(value);
    if (!host) return;
    writes.current = writes.current
      .then(() => host.SetCutoff(value))
      .catch((e: unknown) => setError(e instanceof Error ? e.message : String(e)));
  };

  return [since, change] as const;
}

export function useTemplates(host: CreationsHost | undefined, setError: (message: string) => void) {
  const [loaded, setLoaded] = useState<DraftTemplates | null>(null);
  const [edits, setEdits] = useState<Partial<Record<DraftKindId, string>>>({});

  useEffect(() => {
    let live = true;
    host?.GetTemplates()
      .then(reply => { if (live) setLoaded(reply); })
      .catch((e: unknown) => { if (live) setError(e instanceof Error ? e.message : String(e)); });
    return () => { live = false; };
  }, [host, setError]);

  const stored = (kind: DraftKindId) => loaded?.templates.find(t => t.kind === kind);
  const text = (kind: DraftKindId) => edits[kind] ?? stored(kind)?.text ?? '';
  const edit = (kind: DraftKindId, value: string) => setEdits(current => ({ ...current, [kind]: value }));

  const dirty = (kind: DraftKindId) => edits[kind] !== undefined && edits[kind] !== stored(kind)?.text;

  const save = async (kind: DraftKindId, value: string) => {
    if (!host) return;
    const before = edits[kind];
    const entry = await host.SetTemplate(kind, value);
    // The listing never loaded, so the typed text is the only copy left to show.
    if (!loaded) return;
    setLoaded(current => current && {
      ...current,
      templates: current.templates.map(t => (t.kind === entry.kind ? entry : t)),
    });
    setEdits(current => (current[kind] === before ? { ...current, [kind]: undefined } : current));
  };

  return { placeholders: loaded?.placeholders ?? [], stored, text, edit, dirty, save };
}
