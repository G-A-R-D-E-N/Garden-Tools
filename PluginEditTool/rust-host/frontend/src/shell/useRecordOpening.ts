import { useCallback, useEffect, useRef, useState, type Dispatch, type SetStateAction } from 'react';
import type { ConflictMatrix, SearchHit } from '../core/backend';
import { errorMessage } from '../core/errors';
import type { RecordNode } from './ExplorerTree';
import { recordTabId, type OpenRecordItem } from './recordsWorkspaceTypes';

type SetError = Dispatch<SetStateAction<string>>;

async function fetchMatrix(back: { GetConflictMatrix(formKey: string): Promise<string> }, formKey: string) {
  const json = await back.GetConflictMatrix(formKey);
  return json ? (JSON.parse(json) as ConflictMatrix | null) : null;
}

function useLatestOpen(setErrorStr: SetError) {
  const [recordLoading, setRecordLoading] = useState(false);
  const openSeq = useRef(0);

  const cancelOpen = useCallback(() => {
    openSeq.current++;
    setRecordLoading(false);
  }, []);

  const runOpen = async <T,>(task: (stale: () => boolean) => Promise<T>): Promise<T | undefined> => {
    const mine = ++openSeq.current;
    const stale = () => mine !== openSeq.current;
    setRecordLoading(true);
    try {
      return await task(stale);
    } catch (err) {
      if (!stale()) setErrorStr(errorMessage(err) ?? String(err));
    } finally {
      if (!stale()) setRecordLoading(false);
    }
  };

  return { recordLoading, cancelOpen, runOpen };
}

// One tab per form key and plugin; a lookup that names no plugin reuses a tab of that form key.
function placeRecord(prev: OpenRecordItem[], rec: OpenRecordItem, activeId: string, anyPlugin: boolean) {
  const formKey = rec.matrix.FormKey;
  const sameForm = prev.filter(r => r.matrix?.FormKey === formKey);
  const open = anyPlugin
    ? sameForm.find(r => recordTabId(r) === activeId) ?? sameForm[0]
    : sameForm.find(r => r.plugin.toLowerCase() === rec.plugin.toLowerCase());
  if (open) {
    const replaced = { ...rec, plugin: anyPlugin ? open.plugin : rec.plugin, tabKey: open.tabKey };
    return { id: recordTabId(open), next: prev.map(r => (r === open ? replaced : r)) };
  }
  const taken = prev.some(r => recordTabId(r) === formKey);
  const added = taken ? { ...rec, tabKey: `${formKey}|${rec.plugin}` } : rec;
  return { id: recordTabId(added), next: [...prev, added] };
}

function useRecordTabs() {
  const [openRecords, setOpenRecords] = useState<OpenRecordItem[]>([]);
  const [activeKey, setActiveKey] = useState<string>('');
  const openRecord = openRecords.find(r => r.matrix && recordTabId(r) === activeKey) ?? null;
  const activeRef = useRef(activeKey);
  useEffect(() => { activeRef.current = activeKey; }, [activeKey]);

  const putRecord = useCallback((rec: OpenRecordItem, anyPlugin = false) => {
    if (!rec.matrix?.FormKey) return;
    setOpenRecords(prev => {
      const { id, next } = placeRecord(prev, rec, activeRef.current, anyPlugin);
      setActiveKey(id);
      return next;
    });
  }, []);

  const closeTabs = useCallback((closing: (record: OpenRecordItem) => boolean) => {
    setOpenRecords(prev => {
      const at = prev.findIndex(closing);
      if (at === -1) return prev;
      const next = prev.filter(r => !closing(r));
      const neighbour = next[at] ?? next[at - 1];

      setActiveKey(cur => (next.some(r => recordTabId(r) === cur) ? cur : neighbour ? recordTabId(neighbour) : ''));
      return next;
    });
  }, []);
  const closeRecordTab = useCallback((id: string) => closeTabs(r => recordTabId(r) === id), [closeTabs]);
  const closeRecord = useCallback((formKey: string) => closeTabs(r => r.matrix.FormKey === formKey), [closeTabs]);

  return { openRecords, setOpenRecords, activeKey, setActiveKey, openRecord, putRecord, closeRecordTab, closeRecord };
}

async function refetchTab(
  back: Parameters<typeof fetchMatrix>[0],
  formKey: string,
  { closeRecord, setOpenRecords }: ReturnType<typeof useRecordTabs>,
  stale: () => boolean,
) {
  const matrix = await fetchMatrix(back, formKey);
  if (stale()) return;
  if (!matrix || !matrix.Plugins || matrix.Plugins.length === 0) {
    closeRecord(formKey);
    return true;
  }
  setOpenRecords(prev => prev.map(r => (r.matrix.FormKey === matrix.FormKey ? { ...r, matrix } : r)));
  return false;
}

function useReloadMatrix(tabs: ReturnType<typeof useRecordTabs>, setErrorStr: SetError, session: number) {
  const { openRecords, openRecord, closeRecord } = tabs;
  const reloadEpoch = useRef(0);
  const latestReload = useRef(new Map<string, number>());
  const seenSession = useRef(session);
  const [closedByLoad, setClosedByLoad] = useState<string[]>([]);

  useEffect(() => {
    if (seenSession.current === session) return;
    seenSession.current = session;
    reloadEpoch.current++;
    const b = window.chrome?.webview?.hostObjects?.backend;
    if (!b) return;
    const stale = () => seenSession.current !== session;
    void Promise.all([...new Set(openRecords.map(r => r.matrix.FormKey))].map(async FormKey => {
      try {
        const closed = await refetchTab(b, FormKey, tabs, stale);
        return closed ? { formKey: FormKey, reason: 'it is not in the loaded plugins.' } : null;
      } catch (err) {
        if (stale()) return null;
        closeRecord(FormKey);
        return { formKey: FormKey, reason: errorMessage(err) ?? String(err) };
      }
    })).then(results => {
      const gone = results.filter(result => result !== null);
      // A non-null entry means its tab was closed while that load was current, so report it even if a newer load started.
      if (gone.length === 0) return;
      setClosedByLoad(prev => [...prev, ...gone.map(g => g.formKey)]);
      const notice = gone.map(g => `Closed ${g.formKey}: ${g.reason}`).join(' ');
      setErrorStr(prev => (prev ? `${prev} ${notice}` : notice));
    });
  });

  const refreshMatrices = async (formKeys: readonly string[]) => {
    const b = window.chrome?.webview?.hostObjects?.backend;
    if (!b || formKeys.length === 0) return;
    const epoch = reloadEpoch.current;
    await Promise.all([...new Set(formKeys)].map(async formKey => {
      const mine = (latestReload.current.get(formKey) ?? 0) + 1;
      latestReload.current.set(formKey, mine);
      const stale = () => epoch !== reloadEpoch.current || latestReload.current.get(formKey) !== mine;
      try {
        await refetchTab(b, formKey, tabs, stale);
      } catch (err) {
        if (!stale()) setErrorStr(errorMessage(err) ?? String(err));
      }
    }));
  };

  const reloadMatrix = () => refreshMatrices(openRecord ? [openRecord.matrix.FormKey] : []);

  return { reloadMatrix, refreshMatrices, closedByLoad };
}

export function useRecordOpening(setErrorStr: SetError, session = 0) {
  const tabs = useRecordTabs();
  const { openRecords, activeKey, setActiveKey, openRecord, putRecord, closeRecordTab } = tabs;
  const { recordLoading, cancelOpen, runOpen } = useLatestOpen(setErrorStr);
  const { reloadMatrix, refreshMatrices, closedByLoad } = useReloadMatrix(tabs, setErrorStr, session);

  const selectRecordTab = useCallback((formKey: string) => {
    cancelOpen();
    setActiveKey(formKey);
  }, [cancelOpen, setActiveKey]);

  const openRecordInView = async (path: string, node: RecordNode) => {
    const app = window.chrome?.webview?.hostObjects?.appInterop;
    const back = window.chrome?.webview?.hostObjects?.backend;
    if (!app || !back) { setErrorStr("Record bridge unavailable."); return; }
    await runOpen(async stale => {
      const formKey = await app.OpenRecord(path);
      if (stale()) return;
      if (!formKey) { setErrorStr(`Couldn't resolve a FormKey for ${node.Key}.`); return; }
      const plugin = path.split(/[\\/]/)[0];
      const matrix = await fetchMatrix(back, formKey);
      if (stale()) return;
      if (!matrix) {
        setErrorStr(`Couldn't build a view of ${node.Key} (${formKey}). The environment may still be `
          + `loading or was just reloaded -- try again, or reload it with Load Game / Mods.`);
        return;
      }
      putRecord({ title: node.Key, plugin, matrix });
    });
  };

  const openHit = async (hit: SearchHit) => {
    const back = window.chrome?.webview?.hostObjects?.backend;
    if (!back) return;
    await runOpen(async stale => {
      const matrix = await fetchMatrix(back, hit.FormKey);
      if (stale()) return;
      if (!matrix) { setErrorStr(`No record for ${hit.FormKey}.`); return; }
      putRecord({ title: hit.EditorID || hit.FormKey, plugin: hit.Plugin, matrix });
    });
  };

  const openByFormKey = async (formKey: string, pluginName: string) => {
    const b = window.chrome?.webview?.hostObjects?.backend;
    if (!b) return true;
    const found = await runOpen(async stale => {
      const matrix = await fetchMatrix(b, formKey);
      if (stale()) return true;
      if (!matrix) { setErrorStr(`No record for ${formKey}.`); return false; }
      putRecord({ title: matrix.EditorID || formKey, plugin: pluginName || matrix.Winner, matrix }, !pluginName);
      return true;
    });
    return found ?? true;
  };

  return {
    openRecords, activeKey, selectRecordTab, recordLoading, openRecord, closeRecordTab,
    openRecordInView, openHit, openByFormKey, reloadMatrix, refreshMatrices, closedByLoad,
  };
}
