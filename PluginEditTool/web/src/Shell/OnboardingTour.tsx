import { useEffect, useLayoutEffect, useState, type CSSProperties } from 'react';
import { Compass, Globe, X } from 'lucide-react';
import { useTranslation } from 'react-i18next';
import { setAppLanguage } from '../i18n';
import { SUPPORTED_LANGUAGES, type SupportedLanguage } from '../i18n/languages';
import type { TourStep } from './tourSteps';
import './OnboardingTour.css';

export interface OnboardingTourProps {
  steps: readonly TourStep[];
  stepIndex: number;
  onNext: () => void;
  onBack: () => void;
  onSkip: () => void;
  onAction?: (kind: NonNullable<TourStep['actionKind']>) => void;
  suspended?: boolean;
  hideLanguage?: boolean;
}

interface RectBox {
  top: number;
  left: number;
  width: number;
  height: number;
}

const POPUP_WIDTH = 360;
const POPUP_HEIGHT_ESTIMATE = 230;
const MARGIN = 14;

export default function OnboardingTour({
  steps,
  stepIndex,
  onNext,
  onBack,
  onSkip,
  onAction,
  suspended = false,
  hideLanguage = false,
}: OnboardingTourProps) {
  const { t, i18n } = useTranslation();
  const step = steps[stepIndex];
  const [anchorRect, setAnchorRect] = useState<RectBox | null>(null);

  useLayoutEffect(() => {
    if (!step || suspended) return;
    const measure = () => {
      if (!step.anchorSelector) {
        setAnchorRect(null);
        return;
      }
      const el = document.querySelector(step.anchorSelector)
        ?? (step.fallbackAnchorSelector ? document.querySelector(step.fallbackAnchorSelector) : null);
      if (!el) {
        setAnchorRect(null);
        return;
      }
      const r = el.getBoundingClientRect();
      if (r.width <= 0 || r.height <= 0) {
        setAnchorRect(null);
        return;
      }
      setAnchorRect({ top: r.top, left: r.left, width: r.width, height: r.height });
    };

    const raf = window.requestAnimationFrame(measure);
    measure();
    window.addEventListener('resize', measure);
    window.addEventListener('scroll', measure, true);
    return () => {
      window.cancelAnimationFrame(raf);
      window.removeEventListener('resize', measure);
      window.removeEventListener('scroll', measure, true);
    };
  }, [step, suspended]);

  useEffect(() => {
    if (suspended) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape') onSkip();
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [onSkip, suspended]);

  if (!step) return null;

  const isFirst = stepIndex === 0;
  const isLast = stepIndex === steps.length - 1;
  const pct = Math.round(((stepIndex + 1) / steps.length) * 100);

  const vw = typeof window !== 'undefined' ? window.innerWidth : 1280;
  const vh = typeof window !== 'undefined' ? window.innerHeight : 800;

  let popupStyle: CSSProperties;
  if (anchorRect) {
    const fitsBelow = anchorRect.top + anchorRect.height + POPUP_HEIGHT_ESTIMATE + MARGIN < vh;
    const top = fitsBelow
      ? anchorRect.top + anchorRect.height + 12
      : Math.max(MARGIN, anchorRect.top - POPUP_HEIGHT_ESTIMATE - 12);
    const maxLeft = Math.max(MARGIN, vw - POPUP_WIDTH - MARGIN);
    const left = Math.min(Math.max(MARGIN, anchorRect.left), maxLeft);
    popupStyle = { top, left };
  } else {
    popupStyle = { right: 20, bottom: 38 };
  }

  const stepTitle = t(`tour.steps.${step.id}.title`, { defaultValue: step.title });
  const stepBody = t(`tour.steps.${step.id}.body`, { defaultValue: step.body });
  const stepTip = step.tip ? t(`tour.steps.${step.id}.tip`, { defaultValue: step.tip }) : undefined;
  const stepAction = step.actionLabel ? t(`tour.steps.${step.id}.action`, { defaultValue: step.actionLabel }) : undefined;
  const currentLang = (SUPPORTED_LANGUAGES.find(l => l.code === i18n.language)?.code ?? 'en') as SupportedLanguage;

  return (
    <>
      {!suspended && anchorRect && (
        <div
          className="tour-spotlight-ring"
          aria-hidden="true"
          style={{
            top: Math.max(0, anchorRect.top - 4),
            left: Math.max(0, anchorRect.left - 4),
            width: anchorRect.width + 8,
            height: anchorRect.height + 8,
          }}
        />
      )}

      <aside
        className="tour-popover glass-panel"
        role="region"
        aria-label={t('tour.ariaLabel')}
        hidden={suspended}
        style={popupStyle}
      >
        <div className="tour-progress-track" aria-hidden="true">
          <div className="tour-progress-fill" style={{ width: `${pct}%` }} />
        </div>

        <div className="tour-head">
          <span className="tour-step-count">
            <Compass size={13} />
            <span>{t('tour.stepCount', { current: stepIndex + 1, total: steps.length })}</span>
          </span>
          <button
            type="button"
            className="tour-close-btn"
            onClick={onSkip}
            title={t('tour.closeTooltip')}
            aria-label={t('tour.closeTooltip')}
          >
            <X size={14} />
          </button>
        </div>

        <h3 className="tour-title">{stepTitle}</h3>
        <p className="tour-body">{stepBody}</p>
        {stepTip && <p className="tour-tip">{stepTip}</p>}

        {isFirst && !hideLanguage && (
          <label className="tour-lang-picker">
            <span className="tour-lang-label">
              <Globe size={13} />
              <span>{t('common.language')}</span>
            </span>
            <select
              aria-label={t('common.language')}
              className="tour-lang-select"
              value={currentLang}
              onChange={e => setAppLanguage(e.target.value as SupportedLanguage)}
            >
              {SUPPORTED_LANGUAGES.map(lang => (
                <option key={lang.code} value={lang.code}>
                  {lang.nativeLabel}
                </option>
              ))}
            </select>
          </label>
        )}

        {step.actionKind && stepAction && onAction && (
          <div className="tour-quick-action">
            <button
              type="button"
              className="button button-primary"
              onClick={() => onAction(step.actionKind!)}
            >
              {stepAction}
            </button>
          </div>
        )}

        <div className="tour-footer">
          <button type="button" className="tour-skip-btn" onClick={onSkip}>
            {t('tour.skipTour')}
          </button>
          <div className="tour-nav-btns">
            <button
              type="button"
              className="button"
              onClick={onBack}
              disabled={isFirst}
            >
              {t('common.back')}
            </button>
            <button
              type="button"
              className="button button-primary"
              onClick={onNext}
            >
              {isLast ? t('common.finish') : t('common.next')}
            </button>
          </div>
        </div>
      </aside>
    </>
  );
}
