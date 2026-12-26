import { act, cleanup, render, waitFor } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import CellPopoutWindow from './CellPopoutWindow';

const state = vi.hoisted(() => ({
  receive: null as ((message: unknown) => void) | null,
  props: null as null | { geometry: Record<string, unknown> },
  posted: [] as unknown[],
  channelId: null as string | null,
}));
vi.mock('./cellPopoutChannel', () => ({ openCellPopoutLink: (receive: (message: unknown) => void, id: string | null) => {
  state.receive = receive;
  state.channelId = id;
  return { post: (message: unknown) => { state.posted.push(message); }, close: vi.fn() };
} }));
vi.mock('../core/backend', () => ({ getCell: () => ({ GetGeometryBatch: async (json: string) => {
  const paths = JSON.parse(json) as string[];
  return JSON.stringify({ geometry: Object.fromEntries(paths.map(path => [path, { shapes: [] }])) });
} }) }));
vi.mock('../panels/cell/viewport/CellViewport', () => ({ default: (props: { geometry: Record<string, unknown> }) => { state.props = props; return null; } }));
afterEach(() => {
  cleanup();
  vi.restoreAllMocks();
  delete (window as { __TAURI__?: unknown }).__TAURI__;
  state.posted.length = 0;
});

// Regression: in the desktop app a closed pop-out leaves an empty window, or the opener stays "popped out".
it('closes through the desktop window and says goodbye on a native close', async () => {
  const close = vi.fn(async () => undefined);
  const closeHandlers: Array<() => void> = [];
  const onCloseRequested = vi.fn(async (handler: () => void) => { closeHandlers.push(handler); return () => undefined; });
  (window as { __TAURI__?: unknown }).__TAURI__ = { window: { getCurrentWindow: () => ({ close, onCloseRequested }) } };
  const browserClose = vi.spyOn(window, 'close').mockImplementation(() => undefined);
  render(<CellPopoutWindow />);
  await waitFor(() => expect(closeHandlers).toHaveLength(1));
  act(() => closeHandlers[0]());
  expect(state.posted).toContainEqual({ kind: 'bye' });
  act(() => state.receive?.({ kind: 'close' }));
  expect(close).toHaveBeenCalledTimes(1);
  expect(browserClose).not.toHaveBeenCalled();
});

// Regression: the pop-out listens on the shared channel and never hears the viewer that opened it.
it('joins the channel of the viewer that opened it', () => {
  window.location.hash = '#/popout/cell-viewport?ch=viewer-7';
  render(<CellPopoutWindow />);
  expect(state.channelId).toBe('viewer-7');
  window.location.hash = '';
});

it('discards geometry for models no longer present in the displayed cell', async () => {
  render(<CellPopoutWindow />);
  const ref = (modelPath: string) => ({ formKey: 'A:B', modelPath, position: { x: 0, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 } });
  act(() => state.receive?.({ kind: 'references', cellKey: 'A', loadVersion: 1, references: [ref('first.nif')], lighting: null }));
  await waitFor(() => expect(state.props?.geometry['first.nif']).toBeTruthy());
  act(() => state.receive?.({ kind: 'references', cellKey: 'B', loadVersion: 2, references: [ref('second.nif')], lighting: null }));
  await waitFor(() => expect(state.props?.geometry['second.nif']).toBeTruthy());
  expect(state.props?.geometry['first.nif']).toBeUndefined();
});
