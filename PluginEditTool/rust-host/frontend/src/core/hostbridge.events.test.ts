import { afterEach, expect, it, vi } from 'vitest';

afterEach(() => {
  vi.useRealTimers();
  vi.unstubAllGlobals();
  vi.resetModules();
  sessionStorage.clear();
});

it('notifies listeners only after an event stream reconnects successfully', async () => {
  vi.useFakeTimers();
  vi.stubGlobal('window', { location: new URL('http://127.0.0.1/#/main'), chrome: undefined });
  const closed = new ReadableStream<Uint8Array>({ start(controller) { controller.close(); } });
  const open = new ReadableStream<Uint8Array>({ start() {} });
  vi.stubGlobal('fetch', vi.fn().mockResolvedValueOnce({ ok: true, body: closed })
    .mockResolvedValueOnce({ ok: true, body: open }));
  await import('./hostbridge');
  const listener = vi.fn();
  window.chrome?.webview?.addEventListener('message', listener);
  await vi.advanceTimersByTimeAsync(1000);
  expect(listener).toHaveBeenCalledWith({ data: { Type: 'EventStreamReconnected' } });
});

it('takes the token from the hash, strips it from the URL, and streams events with the header', async () => {
  const replaceState = vi.fn();
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main?t=abc123'),
    history: { replaceState },
    chrome: undefined,
  });
  const fetchStub = vi.fn(() => new Promise<never>(() => {}));
  vi.stubGlobal('fetch', fetchStub);

  await import('./hostbridge');

  expect(replaceState).toHaveBeenCalledWith(null, '', '/#/main');
  expect(sessionStorage.getItem('fo4ide.token')).toBe('abc123');
  expect(fetchStub).toHaveBeenCalledWith('/events', { headers: { 'X-FO4IDE-Token': 'abc123' } });
});

it('sends the hash token as X-FO4IDE-Token on host RPC calls', async () => {
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main?t=abc'),
    history: { replaceState: vi.fn() },
    chrome: undefined,
  });
  const fetchStub = vi.fn((url: string) => (url === '/rpc'
    ? Promise.resolve({ ok: true, json: async () => ({ ok: true, value: null }) })
    : new Promise<never>(() => {})));
  vi.stubGlobal('fetch', fetchStub);

  await import('./hostbridge');
  await window.chrome?.webview?.hostObjects?.appInterop?.GetPlugins();

  expect(fetchStub).toHaveBeenCalledWith('/rpc', expect.objectContaining({
    headers: { 'Content-Type': 'application/json', 'X-FO4IDE-Token': 'abc' },
  }));
});

it('reuses the stored token when the URL carries none', async () => {
  sessionStorage.setItem('fo4ide.token', 'stored');
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main'),
    chrome: undefined,
  });
  const fetchStub = vi.fn(() => new Promise<never>(() => {}));
  vi.stubGlobal('fetch', fetchStub);

  await import('./hostbridge');

  expect(fetchStub).toHaveBeenCalledWith('/events', { headers: { 'X-FO4IDE-Token': 'stored' } });
});

it('dispatches SSE data blocks split across chunks to host message listeners', async () => {
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main'),
    chrome: undefined,
  });
  const encoder = new TextEncoder();
  let release!: () => void;
  const gate = new Promise<void>(resolve => { release = resolve; });
  const body = new ReadableStream<Uint8Array>({
    start(controller) {
      controller.enqueue(encoder.encode('data: {"Type":"SetStatus"'));
      gate.then(() => controller.enqueue(encoder.encode(',"Text":"Loading"}\n\n: keep-alive\n\n')));
    },
  });
  vi.stubGlobal('fetch', vi.fn().mockResolvedValue({ ok: true, status: 200, body }));

  await import('./hostbridge');

  const delivered = new Promise<unknown>(resolve => {
    window.chrome?.webview?.addEventListener('message', ev => resolve(ev.data));
  });
  release();
  expect(await delivered).toEqual({ Type: 'SetStatus', Text: 'Loading' });
});

it('on HTTP 401 shows one restart notice, stops retrying events, and fails RPC calls with it', async () => {
  vi.useFakeTimers();
  sessionStorage.setItem('fo4ide.token', 'old');
  vi.stubGlobal('window', { location: new URL('http://127.0.0.1:49152/#/main'), chrome: undefined });
  const fetchStub = vi.fn<(url: string) => Promise<unknown>>(() => Promise.resolve({ ok: false, status: 401, statusText: 'Unauthorized', body: null }));
  vi.stubGlobal('fetch', fetchStub);

  const { STALE_SESSION_TEXT } = await import('./hostbridge');
  await expect(window.chrome?.webview?.hostObjects?.appInterop?.GetPlugins()).rejects.toThrow(STALE_SESSION_TEXT);
  await vi.advanceTimersByTimeAsync(5000);

  expect(fetchStub.mock.calls.filter(([url]) => url === '/events')).toHaveLength(1);
  const notices = document.querySelectorAll('[role="alert"]');
  expect(notices).toHaveLength(1);
  expect(notices[0].textContent).toBe(STALE_SESSION_TEXT);
  expect(STALE_SESSION_TEXT).toMatch(/restarted/);
  notices[0].remove();
});

it('without any token, the 401 notice says the page has no access key rather than that FO4IDE restarted', async () => {
  vi.stubGlobal('window', { location: new URL('http://127.0.0.1:49152/#/main'), chrome: undefined });
  vi.stubGlobal('fetch', vi.fn(() => Promise.resolve({ ok: false, status: 401, statusText: 'Unauthorized', body: null })));

  const { STALE_SESSION_TEXT } = await import('./hostbridge');
  await vi.waitFor(() => expect(document.querySelector('[role="alert"]')?.textContent).toBe(STALE_SESSION_TEXT));
  expect(STALE_SESSION_TEXT).toMatch(/no FO4IDE access key/);
  document.querySelector('[role="alert"]')?.remove();
});

it('an RPC call to a backend that is gone fails with a plain sentence, not "Failed to fetch"', async () => {
  vi.stubGlobal('window', { location: new URL('http://127.0.0.1:49152/#/main?t=abc'), history: { replaceState: vi.fn() }, chrome: undefined });
  vi.stubGlobal('fetch', vi.fn((url: string) => (url === '/rpc' ? Promise.reject(new TypeError('Failed to fetch')) : new Promise<never>(() => {}))));

  const { UNREACHABLE_TEXT } = await import('./hostbridge');
  await expect(window.chrome?.webview?.hostObjects?.appInterop?.GetPlugins()).rejects.toThrow(UNREACHABLE_TEXT);
});

it('forwards desktop host events to message listeners over Tauri IPC', async () => {
  const listen = vi.fn<(name: string, handler: (event: { payload: string }) => void) => Promise<() => void>>(async () => () => undefined);
  vi.stubGlobal('window', {
    location: new URL('http://tauri.localhost/#/main'),
    chrome: undefined,
    __TAURI__: { core: { invoke: vi.fn() }, event: { listen } },
  });

  await import('./hostbridge');
  const listener = vi.fn();
  window.chrome?.webview?.addEventListener('message', listener);
  listen.mock.calls[0]![1]({ payload: '{"Type":"PluginChanged"}' });

  expect(listen.mock.calls[0]![0]).toBe('fo4ide-host-event');
  expect(listener).toHaveBeenCalledWith({ data: { Type: 'PluginChanged' } });
});
