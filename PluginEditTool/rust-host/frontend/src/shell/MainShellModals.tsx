import type { UpdateCheckResult } from '../core/backend';
import FindTextModal from '../panels/search/FindTextModal';
import BrokenRefsModal from './BrokenRefsModal';
import HelpModal from './HelpModal';
import LoadGameModal from './LoadGameModal';
import OnboardingTour from './OnboardingTour';
import SettingsModal from './SettingsModal';
import { TOUR_STEPS, type TourStep } from './tourSteps';

export interface MainShellModalsProps {
  brokenRefsReport: string | null;
  onCloseBrokenRefs: () => void;
  showHelp: boolean;
  onCloseHelp: () => void;
  onOpenTutorial: () => void;
  showFindText: boolean;
  onCloseFindText: () => void;
  onOpenByFormKey: (formKey: string, plugin: string) => Promise<unknown>;
  showLoadGame: boolean;
  onCloseLoadGame: () => void;
  onLoadVanillaCurrent: () => Promise<void>;
  onBrowseVanillaFolder: () => Promise<void>;
  onBrowseMo2Folder: () => Promise<void>;
  onLoadDetectedMo2: (path: string) => Promise<void>;
  loadedPluginCount: number;
  mo2Loaded: boolean;
  mo2Profile?: string;
  tourStepIndex: number | null;
  onTourNext: () => void;
  onTourBack: () => void;
  onTourSkip: () => void;
  onTourGoToStep: (idx: number) => void;
  onTourAction: (kind: NonNullable<TourStep['actionKind']>) => void;
  onStartTour: () => void;
  tourSuspended: boolean;
  errorStr: string;
  onClearError: () => void;
  showMe: TourStep | null;
  onEndShowMe: () => void;
  showSettings: boolean;
  settingsSection?: string;
  updateInfo: UpdateCheckResult | null;
  onCloseSettings: () => void;
  onUpdateChecked: (info: UpdateCheckResult) => void;
}

export default function MainShellModals({
  brokenRefsReport,
  onCloseBrokenRefs,
  showHelp,
  onCloseHelp,
  onOpenTutorial,
  showFindText,
  onCloseFindText,
  onOpenByFormKey,
  showLoadGame,
  onCloseLoadGame,
  onLoadVanillaCurrent,
  onBrowseVanillaFolder,
  onBrowseMo2Folder,
  onLoadDetectedMo2,
  loadedPluginCount,
  mo2Loaded,
  mo2Profile,
  tourStepIndex,
  onTourNext,
  onTourBack,
  onTourSkip,
  onTourGoToStep,
  onTourAction,
  onStartTour,
  tourSuspended,
  errorStr,
  onClearError,
  showMe,
  onEndShowMe,
  showSettings,
  settingsSection,
  updateInfo,
  onCloseSettings,
  onUpdateChecked,
}: MainShellModalsProps) {
  return (
    <>
      {brokenRefsReport !== null && (
        <BrokenRefsModal report={brokenRefsReport} onClose={onCloseBrokenRefs} />
      )}

      {showHelp && <HelpModal onClose={onCloseHelp} onStartTour={onStartTour} onOpenTutorial={onOpenTutorial} />}

      {showFindText && (
        <FindTextModal
          onClose={onCloseFindText}
          onOpenRecord={(formKey, plugin) => { void onOpenByFormKey(formKey, plugin); }}
        />
      )}

      {showLoadGame && (
        <LoadGameModal
          onClose={onCloseLoadGame}
          onLoadVanillaCurrent={onLoadVanillaCurrent}
          onBrowseVanillaFolder={onBrowseVanillaFolder}
          onBrowseMo2Folder={onBrowseMo2Folder}
          onLoadDetectedMo2={onLoadDetectedMo2}
          mo2Loaded={mo2Loaded}
          mo2Profile={mo2Profile}
        />
      )}

      {tourStepIndex !== null && (
        <OnboardingTour
          steps={TOUR_STEPS}
          stepIndex={tourStepIndex}
          onNext={onTourNext}
          onBack={onTourBack}
          onSkip={onTourSkip}
          onGoToStep={onTourGoToStep}
          onAction={onTourAction}
          onLoadVanillaCurrent={onLoadVanillaCurrent}
          onBrowseVanillaFolder={onBrowseVanillaFolder}
          onBrowseMo2Folder={onBrowseMo2Folder}
          onLoadDetectedMo2={onLoadDetectedMo2}
          loadedPluginCount={loadedPluginCount}
          mo2Loaded={mo2Loaded}
          mo2Profile={mo2Profile}
          errorStr={errorStr}
          onClearError={onClearError}
          suspended={tourSuspended}
        />
      )}

      {showMe && (
        <OnboardingTour
          steps={[showMe]}
          stepIndex={0}
          onNext={onEndShowMe}
          onBack={onEndShowMe}
          onSkip={onEndShowMe}
          onAction={() => undefined}
          hideLanguage
        />
      )}

      {showSettings && (
        <SettingsModal
          onClose={onCloseSettings}
          initialSection={settingsSection}
          initialUpdateInfo={updateInfo}
          onUpdateChecked={onUpdateChecked}
        />
      )}
    </>
  );
}
