import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { CellHost } from '../../../core/backend';
import WorldHeightmapPanel from './WorldHeightmapPanel';
import { worldTerrainVersion } from '../viewport/cellTerrain';
import {
  EMPTY_HEIGHTMAP_FIELDS, exportSummary, heightmapOptions, importResultMessage,
  type HeightmapExportReport, type HeightmapImportReport,
} from './worldHeightmap';

const rpc = vi.hoisted(() => ({ nif: {} as Record<string, unknown> }));

vi.mock('../../../core/backend', () => ({
  getNif: () => rpc.nif,
  getCell: () => null,
}));

const importReport = (over: Partial<HeightmapImportReport> = {}): HeightmapImportReport => ({
  plugin: 'Patch.esp',
  path: 'C:\\maps\\world.png',
  usedSettingsFile: true,
  range: { minX: 0, minY: 0, maxX: 1, maxY: 0 },
  offset: 80,
  scale: 8,
  changedCells: 1,
  unchangedCells: 1,
  cellsWithoutLand: 0,
  malformedCells: 0,
  largestChange: 40,
  cells: [{ gridX: 1, gridY: 0, formKey: '000903:Base.esm', largestChange: 40 }],
  applied: false,
  ...over,
});

afterEach(() => {
  cleanup();
  rpc.nif = {};
});

describe('heightmapOptions', () => {
  it('leaves empty fields out so the native side uses the worldspace bounds and the settings file', () => {
    expect(heightmapOptions(EMPTY_HEIGHTMAP_FIELDS, 'export')).toEqual({ options: {}, error: null });
    expect(heightmapOptions({ ...EMPTY_HEIGHTMAP_FIELDS, minX: '-2', minY: '3', maxX: '4', maxY: '5', offset: '-512.5', scale: '4' }, 'export'))
      .toEqual({ options: { minX: -2, minY: 3, maxX: 4, maxY: 5, offset: -512.5, scale: 4 }, error: null });
  });

  it('refuses a partial range, an inverted range, a fractional cell and a step of zero', () => {
    expect(heightmapOptions({ ...EMPTY_HEIGHTMAP_FIELDS, minX: '0' }, 'export').error).toMatch(/all four/);
    expect(heightmapOptions({ ...EMPTY_HEIGHTMAP_FIELDS, minX: '3', minY: '0', maxX: '1', maxY: '0' }, 'export').error)
      .toMatch(/must not be larger/);
    expect(heightmapOptions({ ...EMPTY_HEIGHTMAP_FIELDS, minX: '1.5' }, 'import').error).toMatch(/whole cell/);
    expect(heightmapOptions({ ...EMPTY_HEIGHTMAP_FIELDS, scale: '0' }, 'import').error).toMatch(/greater than 0/);
  });

  it('reads only the south-west corner for an import', () => {
    expect(heightmapOptions({ ...EMPTY_HEIGHTMAP_FIELDS, minX: '1', maxX: '9' }, 'import'))
      .toEqual({ options: { minX: 1 }, error: null });
  });
});

describe('heightmap messages', () => {
  it('says what was written and which cells were filled flat', () => {
    const report: HeightmapExportReport = {
      path: 'C:\\maps\\world.png', format: 'png', width: 65, height: 33,
      range: { minX: 0, minY: 0, maxX: 1, maxY: 0 }, offset: 80, scale: 8,
      cellsWithLand: 1, cellsWithoutLand: 1, malformedCells: 0, clippedSamples: 0, lowest: 80, highest: 120,
    };
    const text = exportSummary(report);
    expect(text).toContain('65 by 33 heightmap of 2 cells');
    expect(text).toContain('Height = 80 + value × 8');
    expect(text).toContain('1 cell with no land was filled flat');
  });

  it('reports an unchanged image, a write and the cells that could not be written', () => {
    expect(importResultMessage(importReport({ changedCells: 0, cells: [] }))).toMatch(/nothing changed/);
    expect(importResultMessage(importReport({ applied: true, editedCells: 2, skipped: [] })))
      .toBe('Set the terrain of 2 cells in Patch.esp from the heightmap.');
    expect(importResultMessage(importReport({
      applied: false, editedCells: 0,
      skipped: [{ gridX: 1, gridY: 0, formKey: '000903:Base.esm', largestChange: 40, error: 'CellLandMissing' }],
    }))).toBe('No cell could be written: 1, 0 (CellLandMissing).');
  });
});

describe('WorldHeightmapPanel', () => {
  const setup = (confirmed: boolean) => {
    const cell = {
      ExportWorldHeightmap: vi.fn(async () => JSON.stringify({
        path: 'C:\\maps\\world.png', format: 'png', width: 33, height: 33,
        range: { minX: 0, minY: 0, maxX: 0, maxY: 0 }, offset: 80, scale: 8,
        cellsWithLand: 1, cellsWithoutLand: 0, malformedCells: 0, clippedSamples: 0, lowest: 80, highest: 80,
      })),
      ImportWorldHeightmap: vi.fn(async (_w: string, _p: string, _path: string, _o: unknown, apply: boolean) =>
        JSON.stringify(apply ? importReport({ applied: true, editedCells: 1, skipped: [] }) : importReport())),
    } as unknown as CellHost;
    rpc.nif = {
      BrowseForSave: vi.fn(async () => 'C:\\maps\\world.png'),
      BrowseForFile: vi.fn(async () => 'C:\\maps\\world.png'),
    };
    const confirm = vi.fn(async () => confirmed);
    const applyEdit = vi.fn(async (_label: string, act: (c: CellHost, patch: string) => Promise<unknown>) => {
      await act(cell, 'Patch.esp');
      return null;
    });
    render(
      <WorldHeightmapPanel worldspace="000800:Base.esm" cell={cell} confirm={confirm}
        ensurePatch={async () => 'Patch.esp'} applyEdit={applyEdit} appendLog={() => {}} />,
    );
    return { cell, confirm, applyEdit };
  };

  it('exports with the range typed in and shows what was written', async () => {
    const { cell } = setup(true);
    for (const [label, value] of [['Min X', '0'], ['Min Y', '0'], ['Max X', '0'], ['Max Y', '0']]) {
      fireEvent.change(screen.getByLabelText(`Heightmap ${label}`), { target: { value } });
    }
    fireEvent.click(screen.getByText('Export heightmap…'));
    await waitFor(() => expect(screen.getByText(/33 by 33 heightmap of 1 cell/)).toBeTruthy());
    expect(cell.ExportWorldHeightmap).toHaveBeenCalledWith('000800:Base.esm', 'C:\\maps\\world.png',
      { minX: 0, minY: 0, maxX: 0, maxY: 0 });
  });

  it('previews an import, asks, and writes only after the yes', async () => {
    const { cell, confirm, applyEdit } = setup(true);
    const terrainBefore = worldTerrainVersion();
    fireEvent.click(screen.getByText('Import heightmap…'));
    await waitFor(() => expect(screen.getByText('Set the terrain of 1 cell in Patch.esp from the heightmap.')).toBeTruthy());
    expect(confirm).toHaveBeenCalledWith(expect.objectContaining({ message: expect.stringContaining('1 cell would change') }));
    expect(applyEdit).toHaveBeenCalledTimes(1);
    expect(applyEdit).toHaveBeenCalledWith(expect.any(String), expect.any(Function), true);
    expect(worldTerrainVersion()).toBe(terrainBefore + 1);
    expect(cell.ImportWorldHeightmap).toHaveBeenNthCalledWith(1, '000800:Base.esm', 'Patch.esp', 'C:\\maps\\world.png', {}, false);
    expect(cell.ImportWorldHeightmap).toHaveBeenNthCalledWith(2, '000800:Base.esm', 'Patch.esp', 'C:\\maps\\world.png', {}, true);
  });

  it('leaves the terrain alone when the preview is declined', async () => {
    const { cell, applyEdit } = setup(false);
    fireEvent.click(screen.getByText('Import heightmap…'));
    await waitFor(() => expect(screen.getByText('Terrain left as it was.')).toBeTruthy());
    expect(applyEdit).not.toHaveBeenCalled();
    expect(cell.ImportWorldHeightmap).toHaveBeenCalledTimes(1);
  });
});
