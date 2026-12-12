import { act, cleanup, render, waitFor } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import CellPopoutWindow from './CellPopoutWindow';

const state = vi.hoisted(() => ({ receive: null as ((message: unknown) => void) | null, props: null as null | { geometry: Record<string, unknown> } }));
vi.mock('./cellPopoutChannel', () => ({ openCellPopoutLink: (receive: (message: unknown) => void) => {
  state.receive = receive;
  return { post: vi.fn(), close: vi.fn() };
} }));
vi.mock('../core/backend', () => ({ getCell: () => ({ GetGeometryBatch: async (json: string) => {
  const paths = JSON.parse(json) as string[];
  return JSON.stringify({ geometry: Object.fromEntries(paths.map(path => [path, { shapes: [] }])) });
} }) }));
vi.mock('../panels/cell/viewport/CellViewport', () => ({ default: (props: { geometry: Record<string, unknown> }) => { state.props = props; return null; } }));
afterEach(cleanup);

it('discards geometry for models no longer present in the displayed cell', async () => {
  render(<CellPopoutWindow />);
  const ref = (modelPath: string) => ({ formKey: 'A:B', modelPath, position: { x: 0, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 } });
  act(() => state.receive?.({ kind: 'references', cellKey: 'A', loadVersion: 1, references: [ref('first.nif')], lighting: null }));
  await waitFor(() => expect(state.props?.geometry['first.nif']).toBeTruthy());
  act(() => state.receive?.({ kind: 'references', cellKey: 'B', loadVersion: 2, references: [ref('second.nif')], lighting: null }));
  await waitFor(() => expect(state.props?.geometry['second.nif']).toBeTruthy());
  expect(state.props?.geometry['first.nif']).toBeUndefined();
});
