









type Listener = (e: { data: unknown }) => void;

const HOST_OBJECTS = [
  'backend',
  'appInterop',
  'settings',
  'papyrus',
  'papyrusLog',
  'nif',
  'hkx',
  'material',
  'imageTools',
  'masters',
  'records',
  'plugin',
  'archive',
  'assetPipeline',
  'audio',
  'voice',
  'fomod',
  'modProject',
  'mods',
  'cell',
  'graph',
  'strings',
  'previs',
  'diagnostics',
  'swf',
  'dataFiles',
  'lod',
  'patcherini',
  'destructible',
  'debugChecks',
  'debugTools',
  'updater',
  'save',
  'script',
  'assistant',
  'creations',
  'workspace',
] as const;

const TOKEN_KEY = 'fo4ide.token';

function takeToken(): string {
  const [route, query = ''] = window.location.hash.split('?');
  const params = new URLSearchParams(query);
  const fromUrl = params.get('t');
  if (fromUrl !== null) {
    params.delete('t');
    const rest = params.toString();
    const hash = rest ? `${route}?${rest}` : route;
    window.history.replaceState(null, '', `${window.location.pathname}${window.location.search}${hash}`);
  }
  try {
    if (fromUrl) sessionStorage.setItem(TOKEN_KEY, fromUrl);
    return fromUrl || sessionStorage.getItem(TOKEN_KEY) || '';
  } catch {
    return fromUrl || '';
  }
}

type TauriInvoke = <T>(cmd: string, args?: Record<string, unknown>) => Promise<T>;
type RpcEnvelope = { ok?: boolean; value?: unknown; type?: unknown; error?: unknown };

function getTauriInvoke(): TauriInvoke | null {
  const tauri = (window as unknown as { __TAURI__?: { core?: { invoke?: TauriInvoke } } }).__TAURI__;
  return typeof tauri?.core?.invoke === 'function' ? tauri.core.invoke : null;
}

import { isUnportedMethod } from './unportedMethods';
import { handleDataFilesCall, type RpcInvoker } from './dataFilesCompat';
import { adaptQuestStructureFallback, mergeWorkspacePlugins, normalizeRpcResult, resolveCompatCall } from './rpcCompat';

const TOKEN = takeToken();
const USE_TAURI_IPC = !TOKEN && getTauriInvoke() !== null;
let fileDialogsSupported = true;

function isUnsupportedDialogMethod(target: string, method: string): boolean {
  if (fileDialogsSupported) return false;
  return (
    (target === 'settings' && (method === 'BrowseFolder' || method === 'BrowseFile')) ||
    (target === 'appInterop' && method === 'BrowseForMo2Folder')
  );
}

export const STALE_SESSION_TEXT = TOKEN
  ? 'FO4IDE was restarted, so this page lost its connection. Use the new FO4IDE window, or open the link FO4IDE printed when it started.'
  : 'This page has no FO4IDE access key. Use the FO4IDE window, or open the link FO4IDE printed when it started.';
export const UNREACHABLE_TEXT = 'FO4IDE is not reachable. It may have closed or restarted: use the FO4IDE window, or open the link FO4IDE printed when it started.';
let stale = false;

function markStale(): void {
  if (stale) return;
  stale = true;
  const note = document.createElement('div');
  note.setAttribute('role', 'alert');
  note.textContent = STALE_SESSION_TEXT;
  note.style.cssText = 'position:fixed;inset:0 0 auto 0;z-index:100000;padding:12px 16px;background:var(--danger,#b3261e);color:#fff;font-weight:600;text-align:center';
  document.body.append(note);
}

type TauriListen = (event: string, handler: (event: { payload: unknown }) => void) => Promise<unknown>;

function listenTauriEvents(onMessage: (raw: string) => void): void {
  const events = (window as unknown as { __TAURI__?: { event?: { listen?: TauriListen } } }).__TAURI__?.event;
  events?.listen?.('fo4ide-host-event', event => onMessage(String(event.payload)))
    .catch((err: unknown) => console.error('host events unavailable', err));
}

function syncFileDialogsHeader(res: Response): void {
  if (res.headers?.get?.('x-fo4ide-file-dialogs') === 'false') {
    fileDialogsSupported = false;
  }
}

async function streamEvents(onMessage: (raw: string) => void, onConnected: () => void): Promise<void> {
  const res = await fetch('/events', { headers: { 'X-FO4IDE-Token': TOKEN } });
  if (res.status === 401) { markStale(); return; }
  if (!res.ok || !res.body) throw new Error(`events: HTTP ${res.status}`);
  syncFileDialogsHeader(res);
  onConnected();
  const reader = res.body.getReader();
  const decoder = new TextDecoder();
  let buffer = '';
  for (;;) {
    const { value, done } = await reader.read();
    if (done) return;
    buffer += decoder.decode(value, { stream: true });
    for (let end = buffer.indexOf('\n\n'); end >= 0; end = buffer.indexOf('\n\n')) {
      const block = buffer.slice(0, end);
      buffer = buffer.slice(end + 2);
      const lines = block.split('\n').filter(line => line.startsWith('data:'));
      if (lines.length) onMessage(lines.map(line => line.slice(5).replace(/^ /, '')).join('\n'));
    }
  }
}

async function pumpEvents(onMessage: (raw: string) => void, retry = false): Promise<void> {
  await streamEvents(onMessage, () => {
    if (retry) onMessage(JSON.stringify({ Type: 'EventStreamReconnected' }));
  }).catch(() => undefined);
  if (stale) return;
  setTimeout(() => pumpEvents(onMessage, true), 1000);
}

function unwrapRpcEnvelope(target: string, method: string, body: RpcEnvelope): unknown {
  if (!body.ok) {
    if (body.type === 'UnknownMethod' || body.type === 'UnknownTarget') {
      throw new Error(`${target}.${method} is not migrated to the Rust host yet.`);
    }
    const type = typeof body.type === 'string' && body.type ? `${body.type}: ` : '';
    throw new Error(`${target}.${method}: ${type}${body.error ?? 'unknown error'}`);
  }
  return body.value;
}

async function invokeTauri(target: string, method: string, args: unknown[]): Promise<unknown> {
  const invoke = getTauriInvoke();
  if (!invoke) throw new Error(UNREACHABLE_TEXT);
  const body = await invoke<RpcEnvelope>('rpc_invoke', { target, method, args });
  return unwrapRpcEnvelope(target, method, body);
}

async function invokeHttp(target: string, method: string, args: unknown[]): Promise<unknown> {
  const headers: Record<string, string> = { 'Content-Type': 'application/json' };
  if (TOKEN) headers['X-FO4IDE-Token'] = TOKEN;
  const res = await fetch('/rpc', {
    method: 'POST',
    headers,
    body: JSON.stringify({ target, method, args }),
  }).catch(() => { throw new Error(UNREACHABLE_TEXT); });
  if (res.status === 401) { markStale(); throw new Error(STALE_SESSION_TEXT); }
  if (!res.ok) throw new Error(`${target}.${method}: HTTP ${res.status} ${res.statusText}`);
  syncFileDialogsHeader(res);
  return unwrapRpcEnvelope(target, method, await res.json());
}

const QUEST_READS = ['GetQuestStages', 'GetQuestObjectives', 'GetQuestAliases'] as const;
type QuestRead = typeof QUEST_READS[number];

async function questStructureRead(
  invokeRaw: RpcInvoker, target: string, method: string, args: unknown[], err: unknown,
): Promise<unknown> {
  const msg = err instanceof Error ? err.message : String(err);
  const quest = args[1];
  const isQuestRead = target === 'quest' && (QUEST_READS as readonly string[]).includes(method);
  if (!isQuestRead || !msg.includes('PluginNotOpen') || typeof quest !== 'string' || !quest) return null;
  const structure = await invokeRaw('papyrus', 'GetQuestStructure', [quest]);
  return adaptQuestStructureFallback(method as QuestRead, structure);
}

async function adaptedCall(invokeRaw: RpcInvoker, target: string, method: string, args: unknown[]): Promise<unknown> {
  if (target === 'dataFiles') return handleDataFilesCall(method, args, invokeRaw);
  const resolved = resolveCompatCall(target, method, args);
  if (resolved.kind === 'unported') throw new Error(resolved.message);
  if (resolved.kind === 'local') return resolved.value;
  let value: unknown;
  try {
    value = await invokeRaw(resolved.target, resolved.method, resolved.args);
  } catch (err) {
    const adapted = await questStructureRead(invokeRaw, resolved.target, resolved.method, resolved.args, err);
    if (adapted !== null) return adapted;
    throw err;
  }
  if (target === 'backend' && method === 'GetActivePlugins') {
    value = mergeWorkspacePlugins(value, await invokeRaw('workspace', 'ListDirtyPlugins', []).catch(() => undefined));
  }
  return normalizeRpcResult(resolved.target, resolved.method, value, target, method, args);
}

function call(target: string, method: string, args: unknown[]): Promise<unknown> {
  return adaptedCall(USE_TAURI_IPC ? invokeTauri : invokeHttp, target, method, args);
}


function hostObject(name: string) {
  return new Proxy(function () {} as unknown as Record<string, unknown>, {
    get(_t, prop) {
      if (typeof prop !== 'string') return undefined;

      if (prop === 'then' || prop === Symbol.toStringTag as unknown as string) return undefined;
      if (isUnportedMethod(name, prop) || isUnsupportedDialogMethod(name, prop)) return undefined;
      return (...args: unknown[]) => call(name, prop, args);
    },
  });
}

function install() {
  const listeners = new Set<Listener>();
  type NativeWebview = { postMessage?: (message: unknown) => void };
  const host = window as unknown as { chrome?: { webview?: NativeWebview } & Record<string, unknown> };
  const nativeWebview = host.chrome?.webview;
  const nativePostMessage = typeof nativeWebview?.postMessage === 'function'
    ? nativeWebview.postMessage.bind(nativeWebview)
    : null;

  const webview = {
    hostObjects: Object.fromEntries(HOST_OBJECTS.map(n => [n, hostObject(n)])),
    addEventListener: (type: string, fn: Listener) => { if (type === 'message') listeners.add(fn); },
    removeEventListener: (type: string, fn: Listener) => { if (type === 'message') listeners.delete(fn); },
    postMessage: (message?: unknown) => {
      nativePostMessage?.(message);
    },
  };

  host.chrome = { ...host.chrome, webview };
  (window as unknown as { __FO4IDE_HTTP_BRIDGE__: boolean }).__FO4IDE_HTTP_BRIDGE__ = true;


  const dispatch = (raw: string) => {
    let data: unknown;
    try { data = JSON.parse(raw); } catch { data = raw; }
    for (const fn of listeners) {
      try { fn({ data }); } catch (err) { console.error('host message listener failed', err); }
    }
  };
  if (!USE_TAURI_IPC) {
    pumpEvents(dispatch);
  } else {
    listenTauriEvents(dispatch);
  }
}

install();
