import { getTauriWindow } from '../core/closeGuard';

const fallbackCounters = new Map<string, number>();

// Invariant: shared by all app windows; a reused name targets the open window, even the caller itself.
export function nextWindowNumber(key: string): number {
  try {
    const raw = Number(localStorage.getItem(key) || '1');
    const next = Number.isFinite(raw) && raw >= 1 ? Math.floor(raw) + 1 : 2;
    localStorage.setItem(key, String(next));
    return next;
  } catch {
    const next = (fallbackCounters.get(key) ?? 1) + 1;
    fallbackCounters.set(key, next);
    return next;
  }
}

// Scopes a pop-out to the viewer that opened it; every app window hears a shared channel.
export function newPopoutChannelId(): string {
  return `${Date.now().toString(36)}-${Math.random().toString(36).slice(2, 8)}`;
}

export function readPopoutChannelId(hash: string): string | null {
  const qIndex = hash.indexOf('?');
  if (qIndex < 0) return null;
  const value = new URLSearchParams(hash.slice(qIndex + 1)).get('ch')?.trim() ?? '';
  return value || null;
}

export function openPopoutWindow(url: string, name: string): void {
  if (!window.open(url, name)) throw new Error('The window was blocked or could not be created.');
}

// In the desktop app `window.close()` removes only the webview and leaves an empty window.
export function closePopoutWindow(): void {
  const host = getTauriWindow();
  if (!host?.close) {
    window.close();
    return;
  }
  host.close().catch(error => console.error('Could not close the window', error));
}

/** Desktop only: a native window close does not reliably run `pagehide`. */
export function onPopoutWindowClosing(notify: () => void): () => void {
  let stopped = false;
  let unlisten: (() => void) | null = null;
  getTauriWindow()?.onCloseRequested?.(() => { notify(); }).then(off => {
    if (stopped) off();
    else unlisten = off;
  }).catch(error => console.error('Could not watch the window closing', error));
  return () => {
    stopped = true;
    unlisten?.();
  };
}
