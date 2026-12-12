import { afterEach, describe, expect, it, vi } from 'vitest';
import { installCloseGuard, isMainRoute, pendingFromStatus, type CloseGuardTarget } from './closeGuard';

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

  it('removes its listeners when stopped', () => {
    const target = fakeTarget();
    const stop = install({ target, nativeHost: false, readStatus: replies([null]) });
    expect(target.count()).toBe(4);
    stop();
    expect(target.count()).toBe(0);
  });
});
