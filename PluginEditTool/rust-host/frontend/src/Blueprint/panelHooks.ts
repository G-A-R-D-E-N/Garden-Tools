import { useEffect, useMemo, useRef, useState, type Dispatch, type SetStateAction } from 'react';
import type { getGraph } from '../core/backend';
import { errorText } from '../core/errors';
import type { BpDiagnostic, BpDocument, BpPaletteEntry } from './graphModel';
import { pinKey } from './graphModel';
import type { GraphAction } from './graphReducer';

export type GraphHost = ReturnType<typeof getGraph>;
export type NodeRequest = { x: number; y: number; from?: { node: string; pin: string } };
type SetStatus = (status: string) => void;

export function usePaletteSearch(graph: GraphHost, setStatus: SetStatus) {
  const [search, setSearch] = useState('');
  const [entries, setEntries] = useState<BpPaletteEntry[]>([]);
  const [total, setTotal] = useState(0);

  const searchSeq = useRef(0);
  useEffect(() => {
    if (!graph) return undefined;
    const mine = ++searchSeq.current;
    const timer = setTimeout(async () => {
      try {
        const raw = await graph.SearchPalette('any', search, '', 60);
        if (mine !== searchSeq.current) return;
        if (raw.startsWith('Error:')) { setStatus(raw); return; }
        const parsed = JSON.parse(raw) as { entries: BpPaletteEntry[]; total: number };
        setEntries(parsed.entries);
        setTotal(parsed.total);
      } catch (e) {
        if (mine === searchSeq.current) setStatus('Error: ' + errorText(e));
      }
    }, 200);
    return () => clearTimeout(timer);
  }, [search, graph, setStatus]);

  return { search, setSearch, entries, total };
}

function indexDiagnostics(diagnostics: BpDiagnostic[]) {
  const byNode = new Map<string, BpDiagnostic[]>();
  const byPin = new Map<string, BpDiagnostic[]>();
  let errors = 0;
  let warnings = 0;

  for (const diagnostic of diagnostics) {
    if (diagnostic.severity === 'error') errors += 1;
    else warnings += 1;
    if (!diagnostic.nodeId) continue;

    const list = byNode.get(diagnostic.nodeId) ?? [];
    list.push(diagnostic);
    byNode.set(diagnostic.nodeId, list);

    if (!diagnostic.pinId) continue;
    const key = pinKey(diagnostic.nodeId, diagnostic.pinId);
    const pinList = byPin.get(key) ?? [];
    pinList.push(diagnostic);
    byPin.set(key, pinList);
  }
  return { diagByNode: byNode, diagByPin: byPin, errorCount: errors, warningCount: warnings };
}

export type Gate = 'stale' | 'ok' | 'warn' | 'error';

export function useGraphValidation(graph: GraphHost, doc: BpDocument, setStatus: SetStatus) {
  const [validation, setValidation] = useState<{ diagnostics: BpDiagnostic[] } | null>(null);
  const [validatedDoc, setValidatedDoc] = useState<BpDocument | null>(null);

  const validateSeq = useRef(0);
  useEffect(() => {
    if (!graph) return undefined;
    const mine = ++validateSeq.current;
    const timer = setTimeout(async () => {
      try {
        const raw = await graph.ValidateGraph(JSON.stringify(doc));
        if (mine !== validateSeq.current) return;
        if (raw.startsWith('Error:')) { setStatus(raw); return; }
        setValidation(JSON.parse(raw));
        setValidatedDoc(doc);
      } catch (e) {
        if (mine === validateSeq.current) setStatus('Error: ' + errorText(e));
      }
    }, 600);
    return () => clearTimeout(timer);
  }, [doc, graph, setStatus]);

  const index = useMemo(() => indexDiagnostics(validation?.diagnostics ?? []), [validation]);

  const gate: Gate =
    doc !== validatedDoc ? 'stale'
      : index.errorCount > 0 ? 'error'
        : index.warningCount > 0 ? 'warn' : 'ok';

  return { ...index, validation, setValidation, setValidatedDoc, gate };
}

export function useBlueprintKeys({ paneActive, picker, menu, setPicker, setMenu, dispatch }: {
  paneActive: boolean;
  picker: NodeRequest | null;
  menu: { x: number; y: number } | null;
  setPicker: Dispatch<SetStateAction<NodeRequest | null>>;
  setMenu: Dispatch<SetStateAction<{ x: number; y: number } | null>>;
  dispatch: (action: GraphAction) => void;
}) {
  useEffect(() => {
    if (!paneActive) return;
    const onKey = (event: KeyboardEvent) => {
      const tag = (event.target as HTMLElement)?.tagName;
      if (tag === 'INPUT' || tag === 'TEXTAREA') return;

      if (event.key === 'Delete' || event.key === 'Backspace') {
        event.preventDefault();
        dispatch({ type: 'DELETE_SELECTION' });
      } else if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'z') {
        event.preventDefault();
        dispatch({ type: event.shiftKey ? 'REDO' : 'UNDO' });
      } else if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'y') {
        event.preventDefault();
        dispatch({ type: 'REDO' });
      } else if (event.key === 'Escape') {
        if (menu) setMenu(null);
        else if (picker) setPicker(null);
        else dispatch({ type: 'SELECT_NONE' });
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [paneActive, picker, menu, setPicker, setMenu, dispatch]);
}
