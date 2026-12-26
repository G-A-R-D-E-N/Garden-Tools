import { act, cleanup, renderHook } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import { useShellActions } from './useShellActions';

afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

it('discards a broken-ref report that arrives after a new environment was loaded', async () => {
  let finish!: (report: string) => void;
  const ScanBrokenRefs = () => new Promise<string>(resolve => { finish = resolve; });
  vi.stubGlobal('chrome', { webview: { hostObjects: { appInterop: { ScanBrokenRefs } } } });
  const setStatus = vi.fn();
  const params = {
    setStatus, setErrorStr: vi.fn(), setProgress: vi.fn(), setPlugins: vi.fn(),
    refreshNavigator: async () => {}, refreshPlugins: async () => {},
    hasOpenRecord: false, reloadMatrix: async () => {}, handleSelectMenu: vi.fn(),
  };
  const { result, rerender } = renderHook(
    ({ session }) => useShellActions({ ...params, session }),
    { initialProps: { session: 0 } },
  );

  let scan!: Promise<void>;
  act(() => { scan = result.current.handleScanBrokenRefs(); });
  rerender({ session: 1 });
  await act(async () => { finish('old report'); await scan; });

  expect(result.current.brokenRefsReport).toBeNull();
  expect(result.current.brokenRefsScanning).toBe(false);
  expect(setStatus).toHaveBeenLastCalledWith('Broken-ref scan discarded: the environment changed.');
});

it('clears a shown broken-ref report when a new environment loads', async () => {
  vi.stubGlobal('chrome', { webview: { hostObjects: { appInterop: { ScanBrokenRefs: async () => 'old report' } } } });
  const params = {
    setStatus: vi.fn(), setErrorStr: vi.fn(), setProgress: vi.fn(), setPlugins: vi.fn(),
    refreshNavigator: async () => {}, refreshPlugins: async () => {},
    hasOpenRecord: false, reloadMatrix: async () => {}, handleSelectMenu: vi.fn(),
  };
  const { result, rerender } = renderHook(
    ({ session }) => useShellActions({ ...params, session }),
    { initialProps: { session: 0 } },
  );

  await act(async () => { await result.current.handleScanBrokenRefs(); });
  expect(result.current.brokenRefsReport).toBe('old report');
  rerender({ session: 1 });
  expect(result.current.brokenRefsReport).toBeNull();
});
