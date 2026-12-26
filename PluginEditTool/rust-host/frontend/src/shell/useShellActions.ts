import { useEffect, useLayoutEffect, useRef, useState, type Dispatch, type SetStateAction } from 'react';
import { errorMessage } from '../core/errors';
import { OPEN_LESSON_EVENT } from '../tutorial/openLesson';
import type { RecordNode } from './ExplorerTree';
import { FAVOURITES_CHANGED, readFavourites, removeFavourite } from './favourites';
import type { TopMenuItemId } from './shellNav';

interface UseShellActionsParams {
  setStatus: Dispatch<SetStateAction<string>>;
  setErrorStr: Dispatch<SetStateAction<string>>;
  setProgress: Dispatch<SetStateAction<number | null>>;
  setPlugins: Dispatch<SetStateAction<RecordNode[]>>;
  refreshNavigator: () => Promise<void>;
  refreshPlugins: () => Promise<void>;
  hasOpenRecord: boolean;
  reloadMatrix: () => Promise<void>;
  handleSelectMenu: (id: TopMenuItemId) => void;
  session: number;
}

export function useShellActions({
  setStatus,
  setErrorStr,
  setProgress,
  setPlugins,
  refreshNavigator,
  refreshPlugins,
  hasOpenRecord,
  reloadMatrix,
  handleSelectMenu,
  session,
}: UseShellActionsParams) {
  const [favourites, setFavourites] = useState(readFavourites);
  const [favouritesOpen, setFavouritesOpen] = useState(() => localStorage.getItem('favouritesOpen') !== 'false');
  const [brokenRefsReport, setBrokenRefsReport] = useState<string | null>(null);
  const [brokenRefsScanning, setBrokenRefsScanning] = useState(false);
  const [lessonRequest, setLessonRequest] = useState<{ id: string; n: number } | null>(null);
  const sessionRef = useRef(session);
  const [reportSession, setReportSession] = useState(session);
  if (reportSession !== session) {
    setReportSession(session);
    setBrokenRefsReport(null);
  }

  useLayoutEffect(() => { sessionRef.current = session; }, [session]);

  useEffect(() => { localStorage.setItem('favouritesOpen', String(favouritesOpen)); }, [favouritesOpen]);

  useEffect(() => {
    const sync = () => setFavourites(readFavourites());
    window.addEventListener(FAVOURITES_CHANGED, sync);
    return () => window.removeEventListener(FAVOURITES_CHANGED, sync);
  }, []);

  useEffect(() => {
    const open = (event: Event) => {
      const id = (event as CustomEvent<{ id?: string }>).detail?.id;
      if (!id) return;
      setLessonRequest(prev => ({ id, n: (prev?.n ?? 0) + 1 }));
      handleSelectMenu('tutorial');
    };
    window.addEventListener(OPEN_LESSON_EVENT, open);
    return () => window.removeEventListener(OPEN_LESSON_EVENT, open);
  }, [handleSelectMenu]);

  const handleRemoveFavourite = (key: string) => {
    removeFavourite(key);
    setFavourites(readFavourites());
  };

  const handleScanConflicts = async () => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b) return;
    try {
      setStatus(await b.ScanConflicts());
      await refreshPlugins();
    } catch (err) {
      setErrorStr(errorMessage(err) ?? JSON.stringify(err));
    } finally {
      setProgress(null);
    }
  };

  const handleScanBrokenRefs = async () => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b) return;
    setBrokenRefsScanning(true);
    setStatus('Scanning for broken references...');
    const stale = () => sessionRef.current !== session;
    const discarded = 'Broken-ref scan discarded: the environment changed.';
    try {
      const report = await b.ScanBrokenRefs();
      if (stale()) { setStatus(discarded); return; }
      setBrokenRefsReport(report);
      setStatus('Broken-ref scan complete.');
    } catch (err) {
      if (stale()) setStatus(discarded);
      else setErrorStr(errorMessage(err) ?? JSON.stringify(err));
    } finally {
      setBrokenRefsScanning(false);
      setProgress(null);
    }
  };

  const handleRefresh = async () => {
    const b = window.chrome?.webview?.hostObjects?.appInterop;
    if (!b) return;
    try {
      setPlugins(JSON.parse(await b.RefreshTree()));
      await refreshNavigator();
      if (hasOpenRecord) await reloadMatrix();
      setStatus('Refreshed.');
    } catch (err) {
      setErrorStr(errorMessage(err) ?? JSON.stringify(err));
    }
  };

  return {
    favourites,
    favouritesOpen,
    setFavouritesOpen,
    handleRemoveFavourite,
    brokenRefsReport,
    setBrokenRefsReport,
    brokenRefsScanning,
    lessonRequest,
    handleScanConflicts,
    handleScanBrokenRefs,
    handleRefresh,
  };
}
