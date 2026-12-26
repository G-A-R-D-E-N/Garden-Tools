import { useEffect, useLayoutEffect, useState, type CSSProperties } from 'react';
import { Compass, X } from 'lucide-react';
import { useTranslation } from 'react-i18next';
import type { TourStep } from './tourSteps';

interface RectBox {
  top: number;
  left: number;
  width: number;
  height: number;
}

export interface TourSpotlightProps {
  step: TourStep;
  stepIndex: number;
  totalSteps: number;
  suspended: boolean;
  onNext: () => void;
  onSkip: () => void;
}

const POPUP_WIDTH = 360;
const POPUP_HEIGHT_ESTIMATE = 230;
const MARGIN = 14;

function computePopupStyle(anchorRect: RectBox | null): CSSProperties {
  if (!anchorRect) return { right: 20, bottom: 38 };
  const vw = typeof window !== 'undefined' ? window.innerWidth : 1280;
  const vh = typeof window !== 'undefined' ? window.innerHeight : 800;
  const fitsBelow = anchorRect.top + anchorRect.height + POPUP_HEIGHT_ESTIMATE + MARGIN < vh;
  const top = fitsBelow
    ? anchorRect.top + anchorRect.height + 12
    : Math.max(MARGIN, anchorRect.top - POPUP_HEIGHT_ESTIMATE - 12);
  const maxLeft = Math.max(MARGIN, vw - POPUP_WIDTH - MARGIN);
  const left = Math.min(Math.max(MARGIN, anchorRect.left), maxLeft);
  return { top, left };
}

export default function TourSpotlight({
  step,
  stepIndex,
  totalSteps,
  suspended,
  onNext,
  onSkip,
}: TourSpotlightProps) {
  const { t } = useTranslation();
  const [anchorRect, setAnchorRect] = useState<RectBox | null>(null);

  useLayoutEffect(() => {
    if (suspended) return;
    const measure = () => {
      if (!step.anchorSelector) { setAnchorRect(null); return; }
      const el = document.querySelector(step.anchorSelector)
        ?? (step.fallbackAnchorSelector ? document.querySelector(step.fallbackAnchorSelector) : null);
      if (!el) { setAnchorRect(null); return; }
      const r = el.getBoundingClientRect();
      if (r.width <= 0 || r.height <= 0) { setAnchorRect(null); return; }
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

  const stepTitle = t(`tour.steps.${step.id}.title`, { defaultValue: step.title });
  const stepBody = t(`tour.steps.${step.id}.body`, { defaultValue: step.body });
  const stepTip = step.tip ? t(`tour.steps.${step.id}.tip`, { defaultValue: step.tip }) : undefined;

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
        style={computePopupStyle(anchorRect)}
      >
        <div className="tour-head">
          <span className="tour-step-count">
            <Compass size={13} />
            <span>{t('tour.stepCount', { current: stepIndex + 1, total: totalSteps })}</span>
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
        <div className="tour-footer">
          <button type="button" className="tour-skip-btn" onClick={onSkip}>
            {t('tour.skipTour')}
          </button>
          <button type="button" className="button button-primary" onClick={onNext}>
            {t('common.finish')}
          </button>
        </div>
      </aside>
    </>
  );
}
