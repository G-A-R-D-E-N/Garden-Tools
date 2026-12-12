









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
  'masters',
  'records',
  'plugin',
  'archive',
  'assetPipeline',
  'audio',
  'fomod',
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

const TOKEN = takeToken();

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

async function streamEvents(onMessage: (raw: string) => void, onConnected: () => void): Promise<void> {
  const res = await fetch('/events', { headers: { 'X-FO4IDE-Token': TOKEN } });
  if (res.status === 401) { markStale(); return; }
  if (!res.ok || !res.body) throw new Error(`events: HTTP ${res.status}`);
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

async function call(target: string, method: string, args: unknown[]): Promise<unknown> {
  const headers: Record<string, string> = { 'Content-Type': 'application/json' };
  if (TOKEN) headers['X-FO4IDE-Token'] = TOKEN;
  const res = await fetch('/rpc', {
    method: 'POST',
    headers,
    body: JSON.stringify({ target, method, args }),
  }).catch(() => { throw new Error(UNREACHABLE_TEXT); });
  if (res.status === 401) { markStale(); throw new Error(STALE_SESSION_TEXT); }
  if (!res.ok) throw new Error(`${target}.${method}: HTTP ${res.status} ${res.statusText}`);
  const body = await res.json();
  if (!body.ok) {
    const type = typeof body.type === 'string' && body.type ? `${body.type}: ` : '';
    throw new Error(`${target}.${method}: ${type}${body.error ?? 'unknown error'}`);
  }
  return body.value;
}


function hostObject(name: string) {
  return new Proxy(function () {} as unknown as Record<string, unknown>, {
    get(_t, prop) {
      if (typeof prop !== 'string') return undefined;

      if (prop === 'then' || prop === Symbol.toStringTag as unknown as string) return undefined;
      return (...args: unknown[]) => call(name, prop, args);
    },
  });
}

function install() {
  const listeners = new Set<Listener>();

  const webview = {
    hostObjects: Object.fromEntries(HOST_OBJECTS.map(n => [n, hostObject(n)])),
    addEventListener: (type: string, fn: Listener) => { if (type === 'message') listeners.add(fn); },
    removeEventListener: (type: string, fn: Listener) => { if (type === 'message') listeners.delete(fn); },
    postMessage: () => {  },
  };

  const host = window as unknown as { chrome?: object };
  host.chrome = { ...host.chrome, webview };
  (window as unknown as { __FO4IDE_HTTP_BRIDGE__: boolean }).__FO4IDE_HTTP_BRIDGE__ = true;


  const dispatch = (raw: string) => {
    let data: unknown;
    try { data = JSON.parse(raw); } catch { data = raw; }
    for (const fn of listeners) {
      try { fn({ data }); } catch (err) { console.error('host message listener failed', err); }
    }
  };
  pumpEvents(dispatch);
}

install();
