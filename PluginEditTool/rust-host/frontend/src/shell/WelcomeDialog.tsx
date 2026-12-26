import { useEffect, useRef, type KeyboardEvent, type MouseEvent } from 'react';
import { X } from 'lucide-react';
import { useTranslation } from 'react-i18next';
import '../i18n';
import { DiscordIcon, GardenMark } from './CommunityLink';
import { INVITE_URL, useCommunityInvite } from './community';
import './WelcomeDialog.css';

const FEATURES = ['does1', 'does2', 'does3', 'does4'] as const;
const UPCOMING = ['next1', 'next2', 'next3'] as const;

export default function WelcomeDialog({ onClose }: { onClose: () => void }) {
  const { t } = useTranslation();
  const { failed, linkProps } = useCommunityInvite();
  const dialogRef = useRef<HTMLDivElement>(null);

  useEffect(() => {
    const previous = document.activeElement instanceof HTMLElement ? document.activeElement : null;
    dialogRef.current?.focus({ preventScroll: true });
    return () => { if (previous?.isConnected) previous.focus(); };
  }, []);

  const onKeyDown = (event: KeyboardEvent) => {
    // Keeps the app's window-level shortcuts from acting underneath the popup.
    event.stopPropagation();
    if (event.key === 'Escape') {
      onClose();
      return;
    }
    if (event.key !== 'Tab' || !dialogRef.current) return;
    const stops = Array.from(dialogRef.current.querySelectorAll<HTMLElement>('a[href], button'));
    const edge = event.shiftKey ? stops[0] : stops[stops.length - 1];
    const onDialog = document.activeElement === dialogRef.current;
    if (document.activeElement !== edge && !(onDialog && event.shiftKey)) return;
    event.preventDefault();
    (event.shiftKey ? stops[stops.length - 1] : stops[0]).focus();
  };

  const keepFocus = (event: MouseEvent) => {
    if (event.target === event.currentTarget) event.preventDefault();
  };

  return (
    <div className="welcome-backdrop" onMouseDown={keepFocus}>
      <div ref={dialogRef} className="welcome" role="dialog" aria-modal="true" aria-labelledby="welcome-title" tabIndex={-1} onKeyDown={onKeyDown}>
        <button type="button" className="welcome-close" aria-label={t('welcome.close')} onClick={onClose}>
          <X size={16} />
        </button>

        <header className="welcome-head">
          <span className="community-logo"><GardenMark width={104} /></span>
          <h2 id="welcome-title">{t('welcome.title')}</h2>
          <p>{t('welcome.by')}</p>
        </header>

        <section>
          <h3>{t('welcome.whatTitle')}</h3>
          <p>{t('welcome.whatBody')}</p>
          <ul>{FEATURES.map(key => <li key={key}>{t(`welcome.${key}`)}</li>)}</ul>
          <p className="welcome-note">{t('welcome.alpha')}</p>
        </section>

        <section>
          <h3>{t('welcome.engineTitle')}</h3>
          <p>{t('welcome.engineBody')}</p>
        </section>

        <section>
          <h3>{t('welcome.nextTitle')}</h3>
          <ul>{UPCOMING.map(key => <li key={key}>{t(`welcome.${key}`)}</li>)}</ul>
          <p className="welcome-note">{t('welcome.nextNote')}</p>
        </section>

        <p className="welcome-invite">{t('welcome.join')}</p>
        {failed && <p className="community-error" role="alert">{t('toolhub.inviteFailed', { url: INVITE_URL })}</p>}
        <div className="welcome-actions">
          <a className="welcome-discord" {...linkProps}>
            <DiscordIcon />
            <span>{t('toolhub.joinProject')}</span>
          </a>
          <button type="button" className="button button-primary" onClick={onClose}>
            {t('welcome.start')}
          </button>
        </div>
      </div>
    </div>
  );
}
