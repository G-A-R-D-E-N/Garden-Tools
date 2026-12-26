import { afterEach, describe, expect, it, vi } from 'vitest';
import {
  buildHkxPopoutUrl,
  buildWorkspaceWindowUrl,
  isHkxMainMessage,
  isHkxPopoutIntent,
  openNewWorkspaceWindow,
  openNewWorkspaceWindowWithStatus,
} from './hkxPopoutProtocol';

afterEach(() => {
  vi.restoreAllMocks();
});

describe('HKX viewport pop-out and multi-window protocol', () => {
  it('builds same-origin popout URLs compatible with native PopoutRoute', () => {
    const loc = { origin: 'http://127.0.0.1:49735', pathname: '/' };
    expect(buildHkxPopoutUrl(loc, 'tok123')).toBe('http://127.0.0.1:49735/#/popout/hkx-viewport?t=tok123');
    expect(buildHkxPopoutUrl(loc, null)).toBe('http://127.0.0.1:49735/#/popout/hkx-viewport');
    expect(buildWorkspaceWindowUrl(loc, 'tok123', 2)).toBe('http://127.0.0.1:49735/#/popout/workspace-2?t=tok123');
    expect(buildWorkspaceWindowUrl(loc, null, 3)).toBe('http://127.0.0.1:49735/#/popout/workspace-3');
  });

  it('opens distinct numbered workspace windows via window.open', () => {
    const openSpy = vi.spyOn(window, 'open').mockReturnValue(window);
    const loc = { origin: 'http://127.0.0.1:49735', pathname: '/' };
    const first = openNewWorkspaceWindow(loc, 'abc');
    const second = openNewWorkspaceWindow(loc, 'abc');
    expect(first).not.toBe(second);
    expect(first).toMatch(/#\/popout\/workspace-\d+\?t=abc$/);
    expect(second).toMatch(/#\/popout\/workspace-\d+\?t=abc$/);
    expect(openSpy).toHaveBeenCalledTimes(2);
  });

  // Regression: the desktop host refuses a window and the button silently does nothing.
  it('reports a window that could not be created', () => {
    vi.spyOn(window, 'open').mockReturnValue(null);
    expect(() => openNewWorkspaceWindow({ origin: 'http://tauri.localhost', pathname: '/' }, '')).toThrow(/blocked or could not be created/);
  });

  // Regression: the "could not open" message stays on screen after a retry that works.
  it('clears only its own status error once a window opens', () => {
    let status = 'Ready';
    const setStatus = (next: string | ((current: string) => string)) => {
      status = typeof next === 'function' ? next(status) : next;
    };
    const openSpy = vi.spyOn(window, 'open').mockReturnValue(null);
    openNewWorkspaceWindowWithStatus(setStatus);
    expect(status).toMatch(/^Could not open a new window: /);
    openSpy.mockReturnValue(window);
    openNewWorkspaceWindowWithStatus(setStatus);
    expect(status).toBe('');
    status = 'Saved.';
    openNewWorkspaceWindowWithStatus(setStatus);
    expect(status).toBe('Saved.');
  });

  it('validates main messages and popout intents', () => {
    expect(isHkxMainMessage({ kind: 'close' })).toBe(true);
    expect(isHkxMainMessage({ kind: 'scene' })).toBe(true);
    expect(isHkxMainMessage({ kind: 'other' })).toBe(false);
    expect(isHkxPopoutIntent({ kind: 'hello' })).toBe(true);
    expect(isHkxPopoutIntent({ kind: 'togglePlay' })).toBe(true);
    expect(isHkxPopoutIntent({ kind: 'stepFrame', delta: 1 })).toBe(true);
    expect(isHkxPopoutIntent({ kind: 'stepFrame', delta: 'bad' })).toBe(false);
  });
});
