import { useCallback, useEffect, useState } from 'react';
import type { NifOpenRequest } from '../panels/nif/NifPanel';
import type { ArchiveOpenRequest } from '../panels/archive/ArchivePanel';
import type { RecordTab } from '../panels/record/RecordView';
import { takeStartupFilter, takeStartupView } from '../core/startupOptions';
import { useFindTextShortcut } from '../panels/search/useFindTextShortcut';
import type { TopMenuItemId, WorkbenchTabId } from './shellNav';
import type { ShellTab } from './TopBar';
import { parseFilterSpec, type RecordFilter } from './recordFilter';
import { isFirstLaunch } from './useShellTour';

export function useMainShellState() {
  const [openTabs, setOpenTabs] = useState<WorkbenchTabId[]>(['records']);
  const [archiveRequest, setArchiveRequest] = useState<ArchiveOpenRequest | null>(null);
  const clearArchiveRequest = useCallback(() => setArchiveRequest(null), []);
  const [nifRequest, setNifRequest] = useState<NifOpenRequest | null>(null);
  const clearNifRequest = useCallback(() => setNifRequest(null), []);
  const [startupFilter] = useState<RecordFilter | null>(() => {
    const spec = takeStartupFilter();
    return spec === null ? null : parseFilterSpec(spec).filter ?? null;
  });
  const [activeView, setActiveView] = useState<ShellTab>(
    () => (isFirstLaunch() && takeStartupView() === null && startupFilter === null ? 'home' : 'records'));
  const [treeMode, setTreeMode] = useState<'files' | 'conflicts'>(
    () => startupFilter ? 'files' : (takeStartupView() ?? ((localStorage.getItem('treeMode') as 'files' | 'conflicts') || 'files')));
  useEffect(() => { localStorage.setItem('treeMode', treeMode); }, [treeMode]);

  const [showSettings, setShowSettings] = useState(false);
  const [settingsSection, setSettingsSection] = useState<string | undefined>(undefined);
  const [showHelp, setShowHelp] = useState(false);
  const [showFindText, setShowFindText] = useState(false);
  useFindTextShortcut(useCallback(() => setShowFindText(true), []));
  const [showLoadGame, setShowLoadGame] = useState(false);
  const [railJump, setRailJump] = useState<{ target: string; formKey: string } | null>(null);
  const [recordTab, setRecordTab] = useState<RecordTab>('grid');
  const [errorStr, setErrorStr] = useState<string>('');
  const [status, setStatus] = useState<string>('');
  const [progress, setProgress] = useState<number | null>(null);

  const ensureTabActive = useCallback((id: WorkbenchTabId) => {
    setOpenTabs(prev => (prev.includes(id) ? prev : [...prev, id]));
    setActiveView(id);
  }, []);

  const handleSelectMenu = useCallback((id: TopMenuItemId) => {
    if (id === 'settings') {
      setSettingsSection(undefined);
      setShowSettings(true);
      return;
    }
    if (id === 'home') {
      setActiveView('home');
      return;
    }
    setOpenTabs(prev => (prev.includes(id) ? prev : [...prev, id]));
    setActiveView(id);
  }, []);

  const handleCloseTab = (id: WorkbenchTabId) => {
    const idx = openTabs.indexOf(id);
    if (idx === -1) return;
    const remaining = openTabs.filter(tab => tab !== id);
    setOpenTabs(remaining);
    if (activeView === id) {
      setActiveView(remaining.length === 0 ? 'home' : remaining[Math.max(0, idx - 1)]);
    }
  };

  return {
    openTabs, setOpenTabs, archiveRequest, setArchiveRequest, clearArchiveRequest,
    nifRequest, setNifRequest, clearNifRequest, startupFilter, activeView, setActiveView,
    treeMode, setTreeMode, showSettings, setShowSettings, settingsSection, setSettingsSection,
    showHelp, setShowHelp, showFindText, setShowFindText, showLoadGame, setShowLoadGame,
    railJump, setRailJump, recordTab, setRecordTab,
    errorStr, setErrorStr, status, setStatus, progress, setProgress,
    ensureTabActive, handleSelectMenu, handleCloseTab,
  };
}
