import { afterEach, describe, expect, it, vi } from 'vitest';
import { installCloseGuard, isMainRoute, pendingFromStatus, type CloseGuardTarget } from './closeGuard';
import { holdUnsaved } from './unsavedWork';

type Listener = (event: Event) => void;

function fakeTarget(hash = '#/main') {
  const listeners = new Map<string, Set<Listener>>();
  const target: CloseGuardTarget & { fire(type: string, event?: unknown): void; count(): number; blocks(): boolean } = {
    location: { hash },
    addEventListener: (type, listener) => { (listeners.get(type) ?? listeners.set(type, new Set()).get(type)!).add(listener); },
    removeEventListener: (type, listener) => { listeners.get(type)?.delete(listener); },
    fire: (type, event) => { for (const fn of listeners.get(type) ?? []) (fn as (e: unknown) => void)(event); },
    count: () => [...listeners.values()].reduce((sum, set) => sum + set.size, 0),
    blocks: () => {
      const event = { preventDefault: vi.fn(), returnValue: undefined as unknown };
      target.fire('beforeunload', event);
      if (event.preventDefault.mock.calls.length) expect(event.returnValue).toBe('');
      return event.preventDefault.mock.calls.length > 0;
    },
  };
  return target;
}

const flush = () => new Promise(resolve => setTimeout(resolve, 0));
const replies = (list: unknown[]) => vi.fn(() => {
  const next = list.shift();
  return next instanceof Error ? Promise.reject(next) : Promise.resolve(next);
});

const stops: Array<() => void> = [];
afterEach(() => { while (stops.length) stops.pop()!(); });
const install = (options: Parameters<typeof installCloseGuard>[0]) => {
  const stop = installCloseGuard({ pollMs: 1e9, ...options });
  stops.push(stop);
  return stop;
};

it('pendingFromStatus lists the dirty plugins of a workspace.ListDirtyPlugins reply', () => {
  expect(pendingFromStatus({ plugins: [{ name: 'Patch.esp', dirty: true }, { name: 'Saved.esp', dirty: false }], dirtyCount: 1 }))
    .toEqual(['Patch.esp']);
  expect(pendingFromStatus({ plugins: [], dirtyCount: 0 })).toEqual([]);
});

it('pendingFromStatus reads both GetMo2Status shapes and returns null when there is no list (regression: a reply without pendingPlugins erasing a known-dirty flag)', () => {
  expect(pendingFromStatus({ loaded: false, configuredInstance: 'C:/MO2', pendingPlugins: ['Patch.esp'] })).toEqual(['Patch.esp']);
  expect(pendingFromStatus(JSON.stringify({ loaded: true, profile: 'Default', pendingPlugins: ['A.esp', 'B.esp'] }))).toEqual(['A.esp', 'B.esp']);
  expect(pendingFromStatus({ pendingPlugins: [1, 'A.esp'] })).toEqual(['A.esp']);
  for (const bad of ['not json', null, { loaded: true }, { pendingPlugins: 'A.esp' }]) expect(pendingFromStatus(bad)).toBeNull();
});

it('isMainRoute guards every hash except popouts (regression: a main-window hash other than #/main being unguarded)', () => {
  for (const hash of ['#/main', '#/main?x=1', '', '#/settings', '#/?t=abc']) expect(isMainRoute(hash)).toBe(true);
  for (const hash of ['#/popout/cell', '#/popout/workspace-2?channel=x']) expect(isMainRoute(hash)).toBe(false);
});

describe('installCloseGuard', () => {
  it('adds no listeners inside the native host (regression: a second prompt on top of the native close prompt)', () => {
    const target = fakeTarget();
    const readStatus = vi.fn();
    install({ target, nativeHost: true, readStatus });
    expect(target.count()).toBe(0);
    expect(readStatus).not.toHaveBeenCalled();
  });

  it.each([
    ['blocks unload while a plugin is unsaved', '#/main', [{ pendingPlugins: ['A.esp'] }], true],
    ['lets unload through when nothing is pending', '#/main', [{ pendingPlugins: [] }], false],
    ['does not warn from a popout route', '#/popout/cell', [{ pendingPlugins: ['A.esp'] }], false],
  ])('%s', async (_name, hash, statuses, blocked) => {
    const target = fakeTarget(hash);
    install({ target, nativeHost: false, readStatus: replies(statuses) });
    await flush();
    expect(target.blocks()).toBe(blocked);
  });

  it.each([
    ['clears after a save once focus refreshes it', [{ pendingPlugins: ['A.esp'] }, { pendingPlugins: [] }], false],
    ['keeps the dirty state when the status call fails', [{ pendingPlugins: ['A.esp'] }, new Error('offline'), new Error('offline')], true],
    ['keeps the dirty state when replies carry no list', [{ pendingPlugins: ['A.esp'] }, null, { loaded: true }], true],
  ])('%s (regression: stale or erased dirty flag)', async (_name, statuses, blocked) => {
    const target = fakeTarget();
    const refreshes = statuses.length - 1;
    install({ target, nativeHost: false, readStatus: replies(statuses) });
    await flush();
    for (let i = 0; i < refreshes; i++) { target.fire('focus'); await flush(); }
    expect(target.blocks()).toBe(blocked);
  });

  it('makes one status call while one is in flight and polls again after it settles, also after a failure (regression: overlapping or stopped polls)', async () => {
    vi.useFakeTimers();
    try {
      const target = fakeTarget();
      let settle: (value: unknown) => void = () => {};
      const readStatus = vi.fn(() => new Promise<unknown>((resolve, reject) => { settle = readStatus.mock.calls.length === 1 ? resolve : reject; }));
      install({ target, nativeHost: false, readStatus, pollMs: 100 });
      await vi.advanceTimersByTimeAsync(250);
      target.fire('focus');
      expect(readStatus).toHaveBeenCalledTimes(1);
      settle({ pendingPlugins: [] });
      await vi.advanceTimersByTimeAsync(100);
      expect(readStatus).toHaveBeenCalledTimes(2);
      settle(new Error('offline'));
      await vi.advanceTimersByTimeAsync(100);
      expect(readStatus).toHaveBeenCalledTimes(3);
    } finally {
      vi.useRealTimers();
    }
  });

  it('refreshes when the pointer leaves the window and when the tab is hidden (regression: an edit made within one poll of closing going unwarned)', async () => {
    const target = fakeTarget();
    const readStatus = replies([{ pendingPlugins: [] }, { pendingPlugins: ['A.esp'] }, { pendingPlugins: ['A.esp'] }]);
    install({ target, nativeHost: false, readStatus });
    await flush();
    target.fire('mouseout', { relatedTarget: {} });
    expect(readStatus).toHaveBeenCalledTimes(1);
    target.fire('mouseout', { relatedTarget: null });
    await flush();
    expect(target.blocks()).toBe(true);
    target.fire('visibilitychange');
    expect(readStatus).toHaveBeenCalledTimes(3);
  });

  it('rereads the pending list before the desktop window closes (regression: an edit made since the last poll closing unwarned)', async () => {
    let close: (event: { preventDefault: () => void }) => unknown = () => {};
    const confirm = vi.fn(() => false);
    const onCloseRequested = async (handler: typeof close) => { close = handler; return () => {}; };
    vi.stubGlobal('window', { confirm, __TAURI__: { window: { getCurrentWindow: () => ({ onCloseRequested }) } } });
    try {
      const readStatus = replies([{ pendingPlugins: [] }, { pendingPlugins: ['A.esp'] }, { pendingPlugins: [] }]);
      install({ target: fakeTarget(), nativeHost: false, readStatus });
      await flush();
      const unsaved = { preventDefault: vi.fn() };
      await close(unsaved);
      expect(confirm).toHaveBeenCalledTimes(1);
      expect(unsaved.preventDefault).toHaveBeenCalled();
      const saved = { preventDefault: vi.fn() };
      await close(saved);
      expect(confirm).toHaveBeenCalledTimes(1);
      expect(saved.preventDefault).not.toHaveBeenCalled();
    } finally {
      vi.unstubAllGlobals();
    }
  });

  it.each([
    ['asks when the list cannot be read at close', [{ pendingPlugins: [] }, new Error('offline')], (): boolean => false],
    ['asks about an edit that lands after the first read', [{ pendingPlugins: [] }, { pendingPlugins: [] }, { pendingPlugins: ['A.esp'] }], (): boolean => false],
    ['stays open when there is no confirm dialog', [{ pendingPlugins: ['A.esp'] }, { pendingPlugins: ['A.esp'] }], undefined],
  ])('%s (regression: the desktop window closing unwarned)', async (_name, statuses, confirm) => {
    let close: (event: { preventDefault: () => void }) => unknown = () => {};
    const onCloseRequested = async (handler: typeof close) => { close = handler; return () => {}; };
    vi.stubGlobal('window', { confirm, __TAURI__: { window: { getCurrentWindow: () => ({ onCloseRequested }) } } });
    try {
      install({ target: fakeTarget(), nativeHost: false, readStatus: replies(statuses) });
      await flush();
      const event = { preventDefault: vi.fn() };
      await close(event);
      expect(event.preventDefault).toHaveBeenCalled();
    } finally {
      vi.unstubAllGlobals();
    }
  });

  it('blocks unload and desktop close while a panel holds unsaved work', async () => {
    let close: (event: { preventDefault: () => void }) => unknown = () => {};
    const confirm = vi.fn<(prompt: string) => boolean>(() => false);
    const onCloseRequested = async (handler: typeof close) => { close = handler; return () => {}; };
    vi.stubGlobal('window', { confirm, __TAURI__: { window: { getCurrentWindow: () => ({ onCloseRequested }) } } });
    const release = holdUnsaved('nif', 'paint strokes');
    try {
      const target = fakeTarget();
      install({ target, nativeHost: false, readStatus: replies([{ pendingPlugins: [] }, { pendingPlugins: [] }, { pendingPlugins: [] }]) });
      await flush();
      expect(target.blocks()).toBe(true);
      const unsaved = { preventDefault: vi.fn() };
      await close(unsaved);
      expect(confirm).toHaveBeenCalledWith('You have unsaved paint strokes. Close anyway?');
      expect(unsaved.preventDefault).toHaveBeenCalled();
      release();
      expect(target.blocks()).toBe(false);
      const saved = { preventDefault: vi.fn() };
      await close(saved);
      expect(saved.preventDefault).not.toHaveBeenCalled();
    } finally {
      release();
      vi.unstubAllGlobals();
    }
  });

  it('asks about another window’s unsaved work, and a pop-out asks about its own (regression: work in a second window lost without a prompt)', async () => {
    const stored = new Map([['fo4ide.unsaved.other', JSON.stringify({ labels: ['vehicle project'], instance: 'other-inst', seenAt: Date.now() })]]);
    vi.stubGlobal('localStorage', {
      get length() { return stored.size; },
      key: (index: number) => [...stored.keys()][index] ?? null,
      getItem: (key: string) => stored.get(key) ?? null,
      setItem: (key: string, value: string) => { stored.set(key, value); },
      removeItem: (key: string) => { stored.delete(key); },
    });
    let session: string | null = '1';
    vi.stubGlobal('sessionStorage', { getItem: () => session, setItem: (_key: string, value: string) => { session = value; } });
    const closers: Array<(event: { preventDefault: () => void }) => unknown> = [];
    const onCloseRequested = async (handler: (typeof closers)[number]) => { closers.push(handler); return () => {}; };
    const confirm = vi.fn<(prompt: string) => boolean>(() => false);
    vi.stubGlobal('window', { confirm, __TAURI__: { window: { getCurrentWindow: () => ({ onCloseRequested }) } } });
    let release = () => {};
    try {
      install({ target: fakeTarget(), nativeHost: false, readStatus: async () => ({ pendingPlugins: [] }) });
      await flush();
      const main = { preventDefault: vi.fn() };
      await closers[0](main);
      expect(confirm).toHaveBeenLastCalledWith('You have unsaved vehicle project. Close anyway?');
      expect(main.preventDefault).toHaveBeenCalled();

      stored.clear();
      release = holdUnsaved('vehicle', 'vehicle project');
      expect(stored.size).toBe(1);
      expect(JSON.parse([...stored.values()][0]).labels).toEqual(['vehicle project']);
      const popout = fakeTarget('#/popout/workspace-2');
      install({ target: popout, nativeHost: false, readStatus: async () => ({ pendingPlugins: ['A.esp'] }) });
      await flush();
      expect(popout.blocks()).toBe(true);
      const second = { preventDefault: vi.fn() };
      await closers[1](second);
      expect(second.preventDefault).toHaveBeenCalled();

      confirm.mockReturnValueOnce(true);
      await closers[0]({ preventDefault: vi.fn() });
      expect(stored.size).toBe(0);

      stored.set('fo4ide.unsaved.earlier', JSON.stringify(['vehicle project']));
      session = null;
      install({ target: fakeTarget(), nativeHost: false, readStatus: async () => ({ pendingPlugins: [] }) });
      expect(stored.size).toBe(0);
    } finally {
      release();
      vi.unstubAllGlobals();
    }
  });
  it.each([
    ['asks again for a plugin dirtied before the pop-outs closed', [], ['B.esp'], [false], 1, true],
    ['asks a second time when a pop-out dirtied another plugin', ['A.esp'], ['A.esp', 'B.esp'], [true, false], 2, true],
    ['asks a second time for another open plugin with the same filename', ['one/A.esp'], ['two/A.esp'], [true, false], 2, true],
    ['does not ask twice about edits already given up', ['A.esp'], ['A.esp'], [true], 1, true],
    ['asks when the list cannot be read after the pop-outs close', [], null, [false], 1, true],
    ['does not ask twice about a list that stays unreadable', null, null, [true], 1, true],
    ['leaves the pop-outs open when the first prompt is cancelled', ['A.esp'], ['A.esp'], [false], 1, false],
  ])('%s (regression: an edit lost at exit, or pop-outs lost to a cancelled close)', async (_name, before, after, answers, prompts, closed) => {
    let close: (event: { preventDefault: () => void }) => unknown = () => {};
    const onCloseRequested = async (handler: typeof close) => { close = handler; return () => {}; };
    const main = { label: 'main', destroy: vi.fn(async () => {}) };
    let destroyed = false;
    const popout = { label: 'popout-1', destroy: vi.fn(async () => { await flush(); destroyed = true; }) };
    const cancelled = answers.includes(false);
    const confirm = vi.fn(() => answers.shift());
    vi.stubGlobal('window', {
      confirm,
      __TAURI__: { window: { getCurrentWindow: () => ({ onCloseRequested }), getAllWindows: async () => [main, popout] } },
    });
    try {
      const readStatus = async () => {
        const list = destroyed ? after : before;
        if (!list) throw new Error('offline');
        return { plugins: list.map(path => ({ name: path.split('/').pop(), path, dirty: true })) };
      };
      install({ target: fakeTarget(), nativeHost: false, readStatus });
      await flush();
      const event = { preventDefault: vi.fn() };
      await close(event);
      expect(confirm).toHaveBeenCalledTimes(prompts);
      expect(popout.destroy).toHaveBeenCalledTimes(closed ? 1 : 0);
      expect(main.destroy).not.toHaveBeenCalled();
      expect(event.preventDefault).toHaveBeenCalledTimes(cancelled ? 1 : 0);
    } finally {
      vi.unstubAllGlobals();
    }
  });

  it('removes its listeners when stopped', () => {
    const target = fakeTarget();
    const stop = install({ target, nativeHost: false, readStatus: replies([null]) });
    expect(target.count()).toBe(5);
    stop();
    expect(target.count()).toBe(0);
  });
});
