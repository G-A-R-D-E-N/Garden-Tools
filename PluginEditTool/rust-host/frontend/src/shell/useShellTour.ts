import { useCallback, useLayoutEffect, useRef, useState, type Dispatch, type SetStateAction } from 'react';
import { showMeStep } from '../tutorial/showMe';
import type { TopMenuItemId, WorkbenchTabId } from './shellNav';
import type { ShellTab } from './TopBar';
import { ONBOARDING_STORAGE_KEY, TOUR_STEPS, type TourStep } from './tourSteps';

export const isFirstLaunch = (): boolean => {
  try {
    if (window.location.hash.startsWith('#/popout/')) return false;
    return localStorage.getItem(ONBOARDING_STORAGE_KEY) !== '1';
  } catch {
    return false;
  }
};

interface UseShellTourParams {
  setActiveView: Dispatch<SetStateAction<ShellTab>>;
  setOpenTabs: Dispatch<SetStateAction<WorkbenchTabId[]>>;
  ensureTabActive: (id: WorkbenchTabId) => void;
  setShowLoadGame: Dispatch<SetStateAction<boolean>>;
  setShowSettings: Dispatch<SetStateAction<boolean>>;
  setSettingsSection: Dispatch<SetStateAction<string | undefined>>;
  handleSelectMenu: (id: TopMenuItemId) => void;
}

export function useShellTour({
  setActiveView,
  setOpenTabs,
  ensureTabActive,
  setShowLoadGame,
  setShowSettings,
  setSettingsSection,
  handleSelectMenu,
}: UseShellTourParams) {
  const [tourStepIndex, setTourStepIndex] = useState<number | null>(() => (isFirstLaunch() ? 0 : null));
  const [showMe, setShowMe] = useState<TourStep | null>(null);
  const tourActiveRef = useRef(tourStepIndex !== null);
  useLayoutEffect(() => { tourActiveRef.current = tourStepIndex !== null; });

  const startShowMe = useCallback((targetId: string) => {
    const step = showMeStep(targetId);
    if (!step) return;
    handleSelectMenu(step.targetView);
    setShowMe(step);
  }, [handleSelectMenu]);

  const endShowMe = useCallback(() => {
    setShowMe(null);
    handleSelectMenu('tutorial');
  }, [handleSelectMenu]);

  const navigateToTourStep = useCallback((idx: number) => {
    const target = TOUR_STEPS[idx]?.targetView;
    if (!target) return;
    if (target === 'home') {
      setActiveView('home');
    } else {
      setOpenTabs(prev => (prev.includes(target) ? prev : [...prev, target]));
      setActiveView(target);
    }
  }, [setActiveView, setOpenTabs]);

  const startTour = useCallback(() => {
    setTourStepIndex(0);
    navigateToTourStep(0);
  }, [navigateToTourStep]);

  const finishTour = useCallback(() => {
    setTourStepIndex(null);
    try {
      localStorage.setItem(ONBOARDING_STORAGE_KEY, '1');
    } catch {
      return;
    }
  }, []);

  const handleTourNext = useCallback(() => {
    if (tourStepIndex === null) return;
    if (tourStepIndex >= TOUR_STEPS.length - 1) {
      finishTour();
      return;
    }
    const nextIdx = tourStepIndex + 1;
    setTourStepIndex(nextIdx);
    navigateToTourStep(nextIdx);
  }, [tourStepIndex, finishTour, navigateToTourStep]);

  const handleTourBack = useCallback(() => {
    if (tourStepIndex === null) return;
    const prevIdx = Math.max(0, tourStepIndex - 1);
    setTourStepIndex(prevIdx);
    navigateToTourStep(prevIdx);
  }, [tourStepIndex, navigateToTourStep]);

  const runGameLoad = async (loader: () => Promise<boolean>) => {
    const loaded = await loader();
    if (!loaded) return;
    if (tourActiveRef.current) {
      setTourStepIndex(prev => (prev === 0 && TOUR_STEPS.length > 1 ? 1 : prev));
    } else {
      ensureTabActive('records');
    }
  };

  const handleTourAction = useCallback((kind: NonNullable<TourStep['actionKind']>) => {
    if (kind === 'open-load-game') {
      setShowLoadGame(true);
    } else if (kind === 'open-settings') {
      setSettingsSection(undefined);
      setShowSettings(true);
    }
  }, [setShowLoadGame, setSettingsSection, setShowSettings]);

  return {
    tourStepIndex,
    setTourStepIndex,
    showMe,
    startShowMe,
    endShowMe,
    navigateToTourStep,
    startTour,
    finishTour,
    handleTourNext,
    handleTourBack,
    runGameLoad,
    handleTourAction,
  };
}
