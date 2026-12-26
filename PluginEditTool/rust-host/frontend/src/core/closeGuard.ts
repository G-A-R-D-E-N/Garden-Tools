// Invariant: this module must be imported before hostbridge.ts, which replaces window.chrome.webview and would hide the real WebView2 host.
import { allUnsavedLabels, forgetEarlierRuns, forgetOtherWindows, forgetOwnWork, unsavedLabels } from './unsavedWork';

const TAURI_AT_LOAD = typeof window !== 'undefined' &&
  !!((window as { __TAURI__?: unknown; __TAURI_INTERNALS__?: unknown }).__TAURI__ ||
    (window as { __TAURI__?: unknown; __TAURI_INTERNALS__?: unknown }).__TAURI_INTERNALS__);
export const NATIVE_HOST_AT_LOAD =
  typeof window !== 'undefined' && !TAURI_AT_LOAD && !!(window as { chrome?: { webview?: unknown } }).chrome?.webview;

const DEFAULT_POLL_MS = 5000;
const UNREAD_PROMPT = 'Could not check for unsaved plugin edits. Close anyway?';
const losingPrompt = (unsaved: string[]) => unsaved.length ? `You have unsaved ${unsaved.join(' and ')}. Close anyway?` : '';

type TauriCloseEvent = { preventDefault?: () => void };
interface TauriWindowApi {
  label?: string;
  onCloseRequested?: (handler: (event: TauriCloseEvent) => void | Promise<void>) => Promise<() => void>;
  close?: () => Promise<void>;
}

export function getTauriWindow(): TauriWindowApi | null {
  if (typeof window === 'undefined') return null;
  const api = (window as unknown as { __TAURI__?: { window?: { getCurrentWindow?: () => TauriWindowApi } } }).__TAURI__?.window;
  if (!api?.getCurrentWindow) return null;
  try { return api.getCurrentWindow(); } catch { return null; }
}

type Popout = { label: string; destroy: () => Promise<void> };

async function listPopouts(): Promise<Popout[]> {
  const api = (window as unknown as { __TAURI__?: { window?: { getAllWindows?: () => Promise<Popout[]> } } })
    .__TAURI__?.window;
  try {
    return ((await api?.getAllWindows?.()) ?? []).filter(other => other.label.startsWith('popout-'));
  } catch {
    return [];
  }
}

// Best effort: popout.rs:close_popouts_with still closes them after main. Reread the dirty list afterwards.
async function closePopouts(): Promise<boolean> {
  const popouts = await listPopouts();
  const results = await Promise.allSettled(popouts.map(other => other.destroy()));
  return results.every(result => result.status === 'fulfilled');
}

type DirtyEntry = { name?: unknown; path?: unknown; dirty?: unknown };

export function pendingFromStatus(status: unknown, idOf = (plugin: DirtyEntry) => plugin.name): string[] | null {
  let value = status;
  if (typeof value === 'string') {
    try { value = JSON.parse(value); } catch { return null; }
  }
  if (!value || typeof value !== 'object') return null;
  const { pendingPlugins, plugins } = value as { pendingPlugins?: unknown; plugins?: unknown };
  const list = Array.isArray(plugins)
    ? (plugins as DirtyEntry[]).filter(p => p?.dirty === true).map(idOf)
    : pendingPlugins;
  return Array.isArray(list) ? list.filter((name): name is string => typeof name === 'string') : null;
}

export function isMainRoute(hash: string): boolean {
  return !hash.split('?')[0].startsWith('#/popout/');
}

// A "New window" workspace edits like the main one; the other popouts only view.
const isEditableRoute = (hash: string) => isMainRoute(hash) || hash.startsWith('#/popout/workspace-');

// Two open plugins can share a filename, so the guard tells them apart by path.
const dirtyPaths = (status: unknown) => pendingFromStatus(status, plugin => plugin.path ?? plugin.name);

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
  if (isMainRoute(target.location.hash)) forgetEarlierRuns();
  let pending: string[] = [];
  let stopped = false;

  let inFlight = false;

  const refresh = () => {
    if (inFlight) return;
    inFlight = true;
    try {
      readStatus().then(
        status => { inFlight = false; if (!stopped) pending = dirtyPaths(status) ?? pending; },
        () => { inFlight = false; },
      );
    } catch {
      inFlight = false;
    }
  };
  const onBeforeUnload = (event: Event) => {
    const hash = target.location.hash;
    const pluginEdits = pending.length > 0 && isMainRoute(hash);
    if ((!pluginEdits && unsavedLabels().length === 0) || !isEditableRoute(hash)) return;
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
  target.addEventListener('pagehide', forgetOwnWork);
  refresh();

  let unlistenClose: (() => void) | null = null;
  const appWindow = getTauriWindow();
  if (appWindow?.onCloseRequested) {
    void appWindow.onCloseRequested(async event => {
      if (stopped || !isEditableRoute(target.location.hash)) return;
      const stayOpen = (prompt: string | false) => {
        if (!prompt || window.confirm?.(prompt)) return false;
        event.preventDefault?.();
        return true;
      };
      if (!isMainRoute(target.location.hash)) {
        if (!stayOpen(losingPrompt(unsavedLabels()))) forgetOwnWork();
        return;
      }
      const readNow =() => Promise.resolve().then(readStatus).then(
        status => { pending = dirtyPaths(status) ?? pending; return false; },
        () => true,
      );
      const closePrompt = () => losingPrompt([...(pending.length ? ['plugin edits'] : []), ...allUnsavedLabels()]);
      const unread = await readNow();
      const accepted = pending;
      const shownLabels = new Set([...(pending.length ? ['plugin edits'] : []), ...allUnsavedLabels()]);
      if (stayOpen(closePrompt() || (unread && UNREAD_PROMPT))) return;
      const closedPopouts = await closePopouts();
      if (closedPopouts) forgetOtherWindows();
      const unreadAfter = await readNow();
      const addedPaths = pending.some(path => !accepted.includes(path));
      const newLabels = allUnsavedLabels().filter(label => !shownLabels.has(label));
      const finalPrompt = losingPrompt([...(addedPaths ? ['plugin edits'] : []), ...newLabels]);
      if (!stayOpen(finalPrompt || (unreadAfter && !unread && UNREAD_PROMPT))) forgetOwnWork();
    }).then(unlisten => {
      if (stopped) unlisten();
      else unlistenClose = unlisten;
    }).catch(() => {});
  }

  return () => {
    stopped = true;
    clearInterval(timer);
    unlistenClose?.();
    target.removeEventListener('beforeunload', onBeforeUnload);
    target.removeEventListener('focus', refresh);
    target.removeEventListener('visibilitychange', refresh);
    target.removeEventListener('mouseout', onMouseOut);
    target.removeEventListener('pagehide', forgetOwnWork);
  };
}
