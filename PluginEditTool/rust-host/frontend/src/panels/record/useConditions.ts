import { useEffect, useState } from 'react';
import type { ConditionDto } from '../../core/backend';
import { errorText } from '../../core/errors';

export const back = () => window.chrome?.webview?.hostObjects?.backend;

export interface ParamSlot { label: string; kind: 'record' | 'number' | 'text'; types: string; }
type ParamTable = Record<string, ParamSlot[]>;

export type PickTarget = { index: number; key: 'param1' | 'param2' | 'reference' | 'compareGlobal'; types: string };

type Bridge = NonNullable<ReturnType<typeof back>>;

interface RowTarget {
  setRows: (rows: ConditionDto[]) => void;
  setError: (message: string) => void;
  setLoadFailed: (failed: boolean) => void;
}

async function loadRows(read: () => Promise<string>, isCancelled: () => boolean, to: RowTarget): Promise<boolean> {
  try {
    const raw = await read();
    const parsed = JSON.parse(raw);
    if (isCancelled()) return false;
    if (Array.isArray(parsed)) to.setRows(parsed);
    else { to.setError(String(raw)); to.setLoadFailed(true); }
  } catch (e) { if (!isCancelled()) { to.setError('Could not read conditions: ' + errorText(e)); to.setLoadFailed(true); } }
  return true;
}

interface LookupTarget {
  setFunctions: (functions: string[]) => void;
  setRunOns: (runOns: string[]) => void;
  setParamTable: (table: ParamTable) => void;
  setError: (update: (prev: string) => string) => void;
}

async function loadLookups(b: Bridge, to: LookupTarget) {
  const { setFunctions, setRunOns, setParamTable, setError } = to;
  try { setFunctions(JSON.parse(await b.GetConditionFunctions())); }
  catch (e) { setError(prev => prev || 'Could not read condition functions: ' + errorText(e)); setFunctions([]); }
  try { setRunOns(JSON.parse(await b.GetConditionRunOnTypes())); }
  catch (e) { setError(prev => prev || 'Could not read run-on types: ' + errorText(e)); setRunOns(['Subject']); }
  try { setParamTable(JSON.parse(await b.GetConditionFunctionParams())); }
  catch (e) { setError(prev => prev || 'Could not read function parameters: ' + errorText(e)); setParamTable({}); }
}

function formKeys(rows: ConditionDto[]): string[] {
  const keys = new Set<string>();
  for (const r of rows) {
    for (const v of [r.param1, r.param2, r.reference, r.compareGlobal])
      if (typeof v === 'string' && /^[0-9A-Fa-f]{6}:/.test(v)) keys.add(v);
  }
  return [...keys];
}

function useRecordLabels(rows: ConditionDto[] | null, setError: (update: (prev: string) => string) => void) {
  const [labels, setLabels] = useState<Record<string, string>>({});

  useEffect(() => {
    const b = back();
    if (!b || !rows) return;
    const missing = formKeys(rows).filter(k => !(k in labels));
    if (missing.length === 0) return;
    (async () => {
      try {
        const got = JSON.parse(await b.ResolveFormKeyLabels(missing.join(',')));
        setLabels(prev => ({ ...prev, ...got }));
      } catch (e) { setError(prev => prev || 'Could not resolve record names: ' + errorText(e)); }
    })();
  }, [rows, setError]);

  return labels;
}

export function useConditions(plugin: string, record: string, path: string, draftRows: ConditionDto[] | undefined) {
  const fromBackend = draftRows === undefined;
  const [rows, setRows] = useState<ConditionDto[] | null>(() => (draftRows ? draftRows : back() ? null : []));
  const [functions, setFunctions] = useState<string[]>([]);
  const [runOns, setRunOns] = useState<string[]>([]);
  const [paramTable, setParamTable] = useState<ParamTable>({});
  const [error, setError] = useState(() => (back() ? '' : 'No backend bridge.'));
  const [loadFailed, setLoadFailed] = useState(fromBackend && !back());

  useEffect(() => {
    const b = back();
    if (!b) return;
    let cancelled = false;
    (async () => {
      if (fromBackend) { setRows(null); setLoadFailed(false); }
      if(fromBackend && !await loadRows(() => b.GetConditionsAt(plugin, record, path), () => cancelled,
        { setRows, setError, setLoadFailed })) return;
      await loadLookups(b, { setFunctions, setRunOns, setParamTable, setError });
    })();
    return () => { cancelled = true; };
  }, [plugin, record, path, fromBackend]);

  const labels = useRecordLabels(rows, setError);

  return { rows, setRows, functions, runOns, paramTable, labels, error, setError, loadFailed };
}
