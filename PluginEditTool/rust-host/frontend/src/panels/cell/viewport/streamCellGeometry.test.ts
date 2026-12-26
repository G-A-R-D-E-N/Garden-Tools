import { describe, expect, it, vi } from 'vitest';
import type { CellHost, CellPlacedReference } from '../../../core/backend';
import type { CellGeoMap } from './cellGeometry';
import { streamCellGeometry } from './streamCellGeometry';

function refsFor(count: number): CellPlacedReference[] {
  return Array.from({ length: count }, (_, i) => ({
    formKey: `${i.toString(16).padStart(6, '0')}:Test.esp`,
    recordType: 'REFR',
    baseFormKey: '000800:Test.esp',
    modelPath: `meshes\\m${i}.nif`,
  } as CellPlacedReference));
}

function batchFor(paths: string[]): string {
  const geometry: Record<string, unknown> = {};
  for (const path of paths) geometry[path] = { shapes: [] };
  return JSON.stringify({ count: paths.length, geometry });
}

describe('streamCellGeometry', () => {
  it('publishes the meshes it already has when a later batch fails', async () => {
    const published: CellGeoMap[] = [];
    let calls = 0;
    const cell = {
      GetGeometryBatch: vi.fn(async (pathsJson: string) => {
        calls += 1;
        if (calls === 3) throw new Error('bridge closed');
        return batchFor(JSON.parse(pathsJson) as string[]);
      }),
      GetGeometryBatchProgress: vi.fn(async () => JSON.stringify({ done: 0, total: 0 })),
    } as unknown as CellHost;

    const run = streamCellGeometry(cell, refsFor(100), new Map(), {
      live: () => true,
      setGeometry: geometry => { published.push(geometry); },
      setGeoProgress: () => {},
      setStatus: () => {},
      appendLog: () => {},
      pollTimerRef: { current: null },
    });

    await expect(run).rejects.toThrow('bridge closed');
    expect(Object.keys(published.at(-1) ?? {})).toHaveLength(24 + 48);
  });

  it('publishes once at completion so multi-chunk streams do not tear down textures mid-load', async () => {
    const published: CellGeoMap[] = [];
    const cell = {
      GetGeometryBatch: vi.fn(async (pathsJson: string) => batchFor(JSON.parse(pathsJson) as string[])),
      GetGeometryBatchProgress: vi.fn(async () => JSON.stringify({ done: 0, total: 0 })),
    } as unknown as CellHost;

    await streamCellGeometry(cell, refsFor(100), new Map(), {
      live: () => true,
      setGeometry: geometry => { published.push(geometry); },
      setGeoProgress: () => {},
      setStatus: () => {},
      appendLog: () => {},
      pollTimerRef: { current: null },
    });

    expect(published).toHaveLength(1);
    expect(Object.keys(published[0])).toHaveLength(100);
  });
});
