import { useCallback, useRef, useState, type MouseEvent } from 'react';
import inviteFile from './community-invite.txt?raw';

export const INVITE_URL = inviteFile.trim();
export const WELCOME_STORAGE_KEY = 'fo4ide.welcome.v1.seen';

type DesktopWindow = { __TAURI__?: { core?: { invoke?: (command: string) => Promise<unknown> } } };

const desktopInvoke = () => (window as unknown as DesktopWindow).__TAURI__?.core?.invoke;

export function useCommunityInvite() {
  const [failed, setFailed] = useState(false);
  const latestAttempt = useRef(0);

  const openInBrowser = (event: MouseEvent) => {
    const invoke = desktopInvoke();
    if (!invoke) return;
    event.preventDefault();
    setFailed(false);
    const attempt = ++latestAttempt.current;
    invoke('open_community_invite').catch(() => { if (attempt === latestAttempt.current) setFailed(true); });
  };

  return {
    failed,
    linkProps: {
      href: INVITE_URL,
      target: '_blank',
      rel: 'noreferrer',
      onClick: openInBrowser,
      onAuxClick: (event: MouseEvent) => { if (event.button === 1) openInBrowser(event); },
      onContextMenu: (event: MouseEvent) => { if (desktopInvoke()) event.preventDefault(); },
    },
  };
}

const isFirstVisit = (): boolean => {
  try {
    if (window.location.hash.startsWith('#/popout/')) return false;
    return localStorage.getItem(WELCOME_STORAGE_KEY) !== '1';
  } catch {
    return false;
  }
};

export function useWelcome() {
  const [open, setOpen] = useState(isFirstVisit);
  const show = useCallback(() => setOpen(true), []);
  const close = useCallback(() => {
    setOpen(false);
    try {
      localStorage.setItem(WELCOME_STORAGE_KEY, '1');
    } catch {
      return;
    }
  }, []);
  return { open, show, close };
}
