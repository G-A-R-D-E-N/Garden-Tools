// Invariant: this module must be imported before hostbridge.ts, which replaces window.chrome.webview and would hide the real WebView2 host.
export const NATIVE_HOST_AT_LOAD =
  typeof window !== 'undefined' && !!(window as { chrome?: { webview?: unknown } }).chrome?.webview;

const DEFAULT_POLL_MS = 5000;

export function pendingFromStatus(status: unknown): string[] | null {
  let value = status;
  if (typeof value === 'string') {
    try { value = JSON.parse(value); } catch { return null; }
  }
  if (!value || typeof value !== 'object') return null;
  const list = (value as { pendingPlugins?: unknown }).pendingPlugins;
  return Array.isArray(list) ? list.filter((name): name is string => typeof name === 'string') : null;
}

export function isMainRoute(hash: string): boolean {
  return !hash.split('?')[0].startsWith('#/popout/');
}

export interface CloseGuardTarget {
  addEventListener(type: string, listener: (event: Event) => void): void;
  removeEventListener(type: string, listener: (event: Event) => void): void;
  location: { hash: string };
}

export interface CloseGuardOptions {
  target: CloseGuardTarget;
  nativeHost: boolean;
  readStatus: () => Promise<unknown>;
  pollMs?: number;
  isHidden?: () => boolean;
}

export function installCloseGuard(options: CloseGuardOptions): () => void {
  if (options.nativeHost) return () => {};
  const { target, readStatus } = options;
  let pending: string[] = [];
  let stopped = false;

  let inFlight = false;

  const refresh = () => {
    if (inFlight) return;
    inFlight = true;
    try {
      readStatus().then(
        status => { inFlight = false; if (!stopped) pending = pendingFromStatus(status) ?? pending; },
        () => { inFlight = false; },
      );
    } catch {
      inFlight = false;
    }
  };
  const onBeforeUnload = (event: Event) => {
    if (pending.length === 0 || !isMainRoute(target.location.hash)) return;
    event.preventDefault();
    (event as BeforeUnloadEvent).returnValue = '';
  };
  const timer = setInterval(() => {
    if (!options.isHidden?.()) refresh();
  }, options.pollMs ?? DEFAULT_POLL_MS);

  target.addEventListener('beforeunload', onBeforeUnload);
  const onMouseOut = (event: Event) => { if (!(event as MouseEvent).relatedTarget) refresh(); };
  target.addEventListener('focus', refresh);
  target.addEventListener('visibilitychange', refresh);
  target.addEventListener('mouseout', onMouseOut);
  refresh();

  return () => {
    stopped = true;
    clearInterval(timer);
    target.removeEventListener('beforeunload', onBeforeUnload);
    target.removeEventListener('focus', refresh);
    target.removeEventListener('visibilitychange', refresh);
    target.removeEventListener('mouseout', onMouseOut);
  };
}
