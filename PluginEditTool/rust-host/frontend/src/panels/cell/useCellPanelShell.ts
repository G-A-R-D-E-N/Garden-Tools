import { useCallback, useLayoutEffect, useRef, useState } from 'react';
import { clampSidebarWidth, loadSidebarWidth, logSeverity, raiseSeverity, type LogSeverity } from './cellPanelData';
import { useViewportWidth } from './cellPanelHooks';
import { LS, setLS } from './cellStorage';

export type SidebarTab = 'info' | 'layers' | 'refs' | 'log';

export function useCellPanelLayout() {
  const [browserOpen, setBrowserOpen] = useState(() => LS('browserOpen', '1') !== '0');
  const [toolsOpen, setToolsOpen] = useState(() => LS('toolsOpen', '1') !== '0');
  const [sidebarPref, setSidebarPref] = useState(() => loadSidebarWidth());
  const viewportWidth = useViewportWidth();
  const sidebarWidth = clampSidebarWidth(sidebarPref, viewportWidth);
  const toggleBrowser = () => setBrowserOpen(prev => { const next = !prev; setLS('browserOpen', next ? '1' : '0'); return next; });
  const toggleTools = () => setToolsOpen(prev => { const next = !prev; setLS('toolsOpen', next ? '1' : '0'); return next; });
  return { browserOpen, toolsOpen, toggleBrowser, toggleTools, sidebarWidth, setSidebarPref, viewportWidth };
}

export function useCellLog() {
  const [busy, setBusy] = useState(false);
  const [status, setStatus] = useState('');
  const [log, setLog] = useState<string[]>([]);
  const [sidebarTab, setSidebarTab] = useState<SidebarTab>('info');
  const [unseen, setUnseen] = useState<LogSeverity | null>(null);
  const sidebarTabRef = useRef(sidebarTab);
  useLayoutEffect(() => { sidebarTabRef.current = sidebarTab; }, [sidebarTab]);
  const appendLog = useCallback((line: string) => {
    setLog(prev => [`[${new Date().toLocaleTimeString()}] ${line}`, ...prev].slice(0, 200));
    if (sidebarTabRef.current !== 'log') setUnseen(prev => raiseSeverity(prev, logSeverity(line)));
  }, []);
  const clearLog = () => setLog([]);
  const clearUnseen = () => setUnseen(null);
  return { busy, setBusy, status, setStatus, log, clearLog, sidebarTab, setSidebarTab, unseen, clearUnseen, appendLog };
}

export type CellLog = ReturnType<typeof useCellLog>;
