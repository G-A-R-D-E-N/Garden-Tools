import { useEffect, useRef, useState, type RefObject } from 'react';
import { Check, Compass, Globe, X } from 'lucide-react';
import { useTranslation } from 'react-i18next';
import { setAppLanguage } from '../i18n';
import { SUPPORTED_LANGUAGES, type SupportedLanguage } from '../i18n/languages';
import type { DetectedToolLocations } from '../core/backend';
import type { TourStep } from './tourSteps';
import TourSpotlight from './TourSpotlight';
import OnboardingStepBody, { OnboardingErrorBanner, type DetectedPaths } from './OnboardingSteps';
import './OnboardingTour.css';

export interface OnboardingTourProps {
  steps: readonly TourStep[];
  stepIndex: number;
  onNext: () => void;
  onBack: () => void;
  onSkip: () => void;
  onGoToStep?: (index: number) => void;
  onAction?: (kind: NonNullable<TourStep['actionKind']>) => void;
  onLoadVanillaCurrent?: () => Promise<void> | void;
  onBrowseVanillaFolder?: () => Promise<void> | void;
  onBrowseMo2Folder?: () => Promise<void> | void;
  onLoadDetectedMo2?: (path: string) => Promise<void> | void;
  loadedPluginCount?: number;
  mo2Loaded?: boolean;
  mo2Profile?: string;
  errorStr?: string;
  onClearError?: () => void;
  suspended?: boolean;
  hideLanguage?: boolean;
}

const FOCUSABLE_SELECTOR = [
  'a[href]',
  'button:not([disabled])',
  'input:not([disabled])',
  'select:not([disabled])',
  'textarea:not([disabled])',
  '[tabindex]:not([tabindex="-1"])',
].join(', ');

function getFocusableElements(container: HTMLElement): HTMLElement[] {
  return Array.from(container.querySelectorAll<HTMLElement>(FOCUSABLE_SELECTOR)).filter(
    el => !el.hasAttribute('hidden') && el.getAttribute('aria-hidden') !== 'true',
  );
}

function useModalFocusManagement(
  dialogRef: RefObject<HTMLDivElement | null>,
  active: boolean,
  onSkip: () => void,
) {
  const previousFocusRef = useRef<HTMLElement | null>(null);

  useEffect(() => {
    const prev = document.activeElement instanceof HTMLElement ? document.activeElement : null;
    previousFocusRef.current = prev;
    return () => {
      const target = previousFocusRef.current;
      if (target && target.isConnected) target.focus();
    };
  }, []);

  useEffect(() => {
    if (!active) return;
    const dialog = dialogRef.current;
    if (dialog && !dialog.contains(document.activeElement)) {
      const focusables = getFocusableElements(dialog);
      (focusables[0] ?? dialog).focus();
    }

    const onKeyDown = (e: KeyboardEvent) => {
      if (e.key === 'Escape') { onSkip(); return; }
      if (e.key !== 'Tab' || !dialog) return;
      const focusables = getFocusableElements(dialog);
      if (focusables.length === 0) {
        e.preventDefault();
        dialog.focus();
        return;
      }
      const first = focusables[0];
      const last = focusables[focusables.length - 1];
      const current = document.activeElement;
      if (e.shiftKey) {
        if (current === first || !dialog.contains(current)) {
          e.preventDefault();
          last.focus();
        }
      } else if (current === last || !dialog.contains(current)) {
        e.preventDefault();
        first.focus();
      }
    };

    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [active, dialogRef, onSkip]);
}

function useDetectedPaths(enabled: boolean, refreshSeq: number): DetectedPaths {
  const [paths, setPaths] = useState<DetectedPaths>({ dataFolder: '', mo2Instance: '' });

  useEffect(() => {
    if (!enabled) return;
    let cancelled = false;
    (async () => {
      const sHost = window.chrome?.webview?.hostObjects?.settings;
      if (!sHost) return;
      let dataFolder = '';
      let mo2Instance = '';
      try {
        const parsed = JSON.parse(await sHost.GetSettings()) as {
          DataFolder?: string;
          Fallout4Path?: string;
          Mo2InstancePath?: string;
        };
        dataFolder = parsed.DataFolder || parsed.Fallout4Path || '';
        mo2Instance = parsed.Mo2InstancePath || '';
      } catch {
        void 0;
      }
      if (sHost.DetectToolLocations) {
        try {
          const det = JSON.parse(await sHost.DetectToolLocations()) as DetectedToolLocations;
          if (!dataFolder) dataFolder = det.dataFolder?.effective || det.dataFolder?.detected || det.fallout4Path?.detected || '';
          if (!mo2Instance) mo2Instance = det.mo2Instance?.effective || det.mo2Instance?.detected || '';
        } catch {
          void 0;
        }
      }
      if (!cancelled) setPaths({ dataFolder, mo2Instance });
    })();
    return () => { cancelled = true; };
  }, [enabled, refreshSeq]);

  return paths;
}

interface OnboardingHeaderProps {
  stepIndex: number;
  totalSteps: number;
  showLanguage: boolean;
  currentLang: SupportedLanguage;
  onSkip: () => void;
}

function OnboardingHeader({ stepIndex, totalSteps, showLanguage, currentLang, onSkip }: OnboardingHeaderProps) {
  const { t } = useTranslation();
  return (
    <header className="onboard-header">
      <div className="onboard-brand">
        <Compass size={16} className="onboard-brand-icon" />
        <span className="onboard-step-label">
          {t('tour.stepCount', { current: stepIndex + 1, total: totalSteps })}
        </span>
      </div>
      <div className="onboard-header-right">
        {showLanguage && (
          <label className="onboard-lang-picker">
            <Globe size={13} />
            <select
              aria-label={t('common.language')}
              className="onboard-lang-select"
              value={currentLang}
              onChange={e => setAppLanguage(e.target.value as SupportedLanguage)}
            >
              {SUPPORTED_LANGUAGES.map(lang => (
                <option key={lang.code} value={lang.code}>{lang.nativeLabel}</option>
              ))}
            </select>
          </label>
        )}
        <button
          type="button"
          className="tour-close-btn"
          onClick={onSkip}
          title={t('tour.closeTooltip')}
          aria-label={t('tour.closeTooltip')}
        >
          <X size={16} />
        </button>
      </div>
    </header>
  );
}

interface OnboardingStepperProps {
  steps: readonly TourStep[];
  stepIndex: number;
  environmentReady: boolean;
  onGoToStep?: (index: number) => void;
}

function OnboardingStepper({ steps, stepIndex, environmentReady, onGoToStep }: OnboardingStepperProps) {
  const { t } = useTranslation();
  return (
    <nav className="onboard-stepper" aria-label={t('tour.setupStepsLabel')}>
      {steps.map((s, idx) => {
        const done = idx < stepIndex || (idx === 0 && environmentReady);
        const active = idx === stepIndex;
        const label = t(`tour.steps.${s.id}.shortLabel`, {
          defaultValue: s.shortLabel ?? t('tour.stepShort', { current: idx + 1 }),
        });
        return (
          <button
            key={s.id}
            type="button"
            className={`onboard-step-pill${active ? ' is-active' : ''}${done ? ' is-done' : ''}`}
            onClick={() => onGoToStep?.(idx)}
            disabled={!onGoToStep}
          >
            <span className="onboard-step-dot">
              {done && !active ? <Check size={11} /> : idx + 1}
            </span>
            <span>{label}</span>
          </button>
        );
      })}
    </nav>
  );
}

interface OnboardingFooterProps {
  isFirst: boolean;
  isLast: boolean;
  nextSecondary: boolean;
  onSkip: () => void;
  onBack: () => void;
  onNext: () => void;
}

function OnboardingFooter({ isFirst, isLast, nextSecondary, onSkip, onBack, onNext }: OnboardingFooterProps) {
  const { t } = useTranslation();
  return (
    <footer className="onboard-footer">
      <button type="button" className="tour-skip-btn" onClick={onSkip}>{t('tour.skipTour')}</button>
      <div className="tour-nav-btns">
        {!isFirst && (
          <button type="button" className="button" onClick={onBack}>{t('common.back')}</button>
        )}
        <button type="button" className={nextSecondary ? 'button' : 'button button-primary'} onClick={onNext}>
          {isLast ? t('common.finish') : t('common.next')}
        </button>
      </div>
    </footer>
  );
}

export default function OnboardingTour(props: OnboardingTourProps) {
  const {
    steps, stepIndex, onNext, onBack, onSkip, onGoToStep, onAction,
    onLoadVanillaCurrent, onBrowseVanillaFolder, onBrowseMo2Folder, onLoadDetectedMo2,
    loadedPluginCount = 0, mo2Loaded = false, mo2Profile, errorStr, onClearError,
    suspended = false, hideLanguage = false,
  } = props;

  const { t, i18n } = useTranslation();
  const step = steps[stepIndex];
  const isSpotlight = hideLanguage && steps.length === 1;
  const dialogRef = useRef<HTMLDivElement | null>(null);
  const [busyChoice, setBusyChoice] = useState('');
  const [refreshSeq, setRefreshSeq] = useState(0);

  const modalActive = !isSpotlight && Boolean(step) && !suspended;
  useModalFocusManagement(dialogRef, modalActive, onSkip);
  const paths = useDetectedPaths(modalActive && step?.id === 'welcome-setup', refreshSeq);

  if (!step) return null;
  if (isSpotlight) {
    return (
      <TourSpotlight
        step={step}
        stepIndex={stepIndex}
        totalSteps={steps.length}
        suspended={suspended}
        onNext={onNext}
        onSkip={onSkip}
      />
    );
  }

  const isFirst = stepIndex === 0;
  const isLast = stepIndex === steps.length - 1;
  const pct = Math.round(((stepIndex + 1) / steps.length) * 100);
  const stepTitle = t(`tour.steps.${step.id}.title`, { defaultValue: step.title });
  const stepBody = t(`tour.steps.${step.id}.body`, { defaultValue: step.body });
  const stepTip = step.tip ? t(`tour.steps.${step.id}.tip`, { defaultValue: step.tip }) : undefined;
  const stepAction = step.actionLabel ? t(`tour.steps.${step.id}.action`, { defaultValue: step.actionLabel }) : undefined;
  const currentLang = (SUPPORTED_LANGUAGES.find(l => l.code === i18n.language)?.code ?? 'en') as SupportedLanguage;
  const hasDirectLoaders = Boolean(onBrowseMo2Folder && onBrowseVanillaFolder && onLoadVanillaCurrent);
  const environmentReady = loadedPluginCount > 0 || mo2Loaded;

  const runLoader = async (id: string, fn?: () => Promise<void> | void) => {
    if (!fn) return;
    setBusyChoice(id);
    try { await fn(); } finally { setBusyChoice(''); setRefreshSeq(n => n + 1); }
  };

  return (
    <div className="onboard-backdrop" hidden={suspended}>
      <div
        ref={dialogRef}
        className="onboard-dialog"
        role="dialog"
        aria-modal="true"
        aria-label={t('tour.ariaLabel')}
        tabIndex={-1}
        hidden={suspended}
      >
        <div className="onboard-progress-track" aria-hidden="true">
          <div className="onboard-progress-fill" style={{ width: `${pct}%` }} />
        </div>
        <OnboardingHeader
          stepIndex={stepIndex}
          totalSteps={steps.length}
          showLanguage={isFirst && !hideLanguage}
          currentLang={currentLang}
          onSkip={onSkip}
        />
        <OnboardingStepper
          steps={steps}
          stepIndex={stepIndex}
          environmentReady={environmentReady}
          onGoToStep={onGoToStep}
        />
        <div className="onboard-content">
          <OnboardingErrorBanner errorStr={errorStr} onClearError={onClearError} />
          <h2 className="onboard-title">{stepTitle}</h2>
          <p className="onboard-body">{stepBody}</p>
          <OnboardingStepBody
            step={step}
            stepAction={stepAction}
            hasDirectLoaders={hasDirectLoaders}
            environmentReady={environmentReady}
            mo2Loaded={mo2Loaded}
            mo2Profile={mo2Profile}
            loadedPluginCount={loadedPluginCount}
            paths={paths}
            busyChoice={busyChoice}
            runLoader={runLoader}
            onAction={onAction}
            onLoadVanillaCurrent={onLoadVanillaCurrent}
            onBrowseVanillaFolder={onBrowseVanillaFolder}
            onBrowseMo2Folder={onBrowseMo2Folder}
            onLoadDetectedMo2={onLoadDetectedMo2}
          />
          {stepTip && <p className="onboard-tip">{stepTip}</p>}
        </div>
        <OnboardingFooter
          isFirst={isFirst}
          isLast={isLast}
          nextSecondary={isFirst && hasDirectLoaders && !environmentReady}
          onSkip={onSkip}
          onBack={onBack}
          onNext={onNext}
        />
      </div>
    </div>
  );
}
