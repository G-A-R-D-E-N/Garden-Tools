import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { LodHost } from '../../core/backend';
import LodPanel from './LodPanel';
import {
  levelOptions, tilesFor, describeCandidates, describeProgress, describeVerify, hostFailure, parseCandidates,
  parsePlan, parseVerify, parseWorlds, sameWorld, verifyProblems, describeGenerate, parseGenerate,
} from './lodClient';

vi.mock('../nif/NifViewport', () => ({ default: () => null }));

describe('LodPanel', () => {
  const WORLD_TILES = [
    { x: 0, line: 'terrain 32 0 0 4' },
    { x: 1, line: 'terrain 32 1 0 9' },
  ];

  function installHost(failing: number[] = [], recorded = 'terrain 32 1 0 9\n'): LodHost {
    const host: LodHost = {
      Worlds: vi.fn(async () => JSON.stringify([
        { name: 'Commonwealth', southwestX: -96, southwestY: -96, stride: 256, levelMin: 4, levelMax: 32 },
      ])),
      Plan: vi.fn(async () => JSON.stringify({
        plan: WORLD_TILES.map(tile => ({
          world: 'commonwealth', kind: 'terrain', level: 32, x: tile.x, y: 0, inputs: tile.x === 0 ? 4 : 9,
          rebuild: !recorded.includes(tile.line),
        })),
        ledger: recorded,
        commit: WORLD_TILES.filter(tile => !recorded.includes(tile.line)).map(tile => tile.line + '\n').join(''),
      })),
      Preview: vi.fn(async () => 'C:\\temp\\garden-lod-tile.btr'),
      Commit: vi.fn(async () => 'terrain 32 0 0 4\nterrain 32 1 0 9\n'),
      Candidates: vi.fn(async () => JSON.stringify({
        world: 'Commonwealth',
        level: 8,
        tiles: 2,
        counts: { referencesSeen: 5, included: 3, skipped: { noMesh: 2 } },
        candidates: [],
      })),
      VerifyWorld: vi.fn(async (_plugins: string, _data: string, _archives: string, _world: string, ledger: string) =>
        host.Verify(_plugins, _data, _archives, ledger)),
      Verify: vi.fn(async (_plugins: string, _data: string, _archives: string, ledger: string) => JSON.stringify({
        missing: WORLD_TILES.filter(tile => !ledger.includes(tile.line)).length,
        ok: WORLD_TILES.filter(tile => ledger.includes(tile.line)).length,
        tiles: WORLD_TILES.map(tile => ({
          world: 'Commonwealth', kind: 'terrain', level: 32, x: tile.x, y: 0,
          state: ledger.includes(tile.line) ? 'ok' : 'missing',
          local: ledger.includes(tile.line) ? 'present' : 'missing',
          ledger: ledger.includes(tile.line) ? 'current' : 'stale',
          bytes: 4096,
          inArchive: false,
        })),
        textures: [],
      })),
      GenerateWorld: vi.fn(async (_plugins: string, _data: string, _archives: string, _world: string, ledger: string,
                                   apply: boolean) => host.Generate(_plugins, _data, _archives, ledger, apply)),
      GenerateScoped: vi.fn(async (_plugins: string, _data: string, _archives: string, _world: string, ledger: string,
                                   apply: boolean) =>
        host.Generate(_plugins, _data, _archives, ledger, apply)),
      Progress: vi.fn(async () => JSON.stringify({ done: 0, total: 0, kind: '', level: 0 })),
      CancelScoped: vi.fn(),
      Generate: vi.fn(async (_plugins: string, _data: string, _archives: string, ledger: string, apply: boolean) => {
        const pending = WORLD_TILES.filter(tile => !ledger.includes(tile.line));
        const status = (tile: { x: number }) =>
          (!apply ? 'would-write' : failing.includes(tile.x) ? 'failed' : 'written');
        const tiles = pending.map(tile => ({
          world: 'Commonwealth', kind: 'terrain', level: 32, x: tile.x, y: 0,
          status: status(tile), bytes: status(tile) === 'written' ? 4096 : 0,
          ...(status(tile) === 'failed' ? { error: 'replacing the tile failed: access denied' } : {}),
        }));
        const written = pending.filter(tile => status(tile) === 'written');
        return JSON.stringify({
          report: {
            apply,
            written: written.length,
            wouldWrite: apply ? 0 : pending.length,
            unsupportedCandidates: 2,
            objectDrops: { unsupported_base: 1, malformed: 1 },
            failed: tiles.length - written.length - (apply ? 0 : pending.length),
            unreadableWorlds: 0,
            tiles,
          },
          ledger: WORLD_TILES.filter(tile => ledger.includes(tile.line) || written.includes(tile))
            .map(tile => tile.line + '\n').join(''),
        });
      }),
    };
    Object.assign(window, { chrome: { webview: { hostObjects: { lod: host } } } });
    return host;
  }

  afterEach(() => {
    cleanup();
    localStorage.clear();
    Reflect.deleteProperty(window, 'chrome');
  });

  describe('levelOptions', () => {
    it('offers only the doubling levels a world covers', () => {
      expect(levelOptions({ name: 'A', southwestX: 0, southwestY: 0, stride: 256, levelMin: 8, levelMax: 32 }))
        .toEqual([8, 16, 32]);
      expect(levelOptions({ name: 'B', southwestX: 0, southwestY: 0, stride: 128, levelMin: 4, levelMax: 0 }))
        .toEqual([4]);
      expect(levelOptions(null)).toEqual([]);
    });
  });

  describe('tilesFor', () => {
    it('matches the plan world case-insensitively and keeps only the chosen level', () => {
      const plan = {
        plan: [
          { world: 'commonwealth', kind: 'terrain', level: 32, x: 0, y: 0, inputs: 1, rebuild: true },
          { world: 'commonwealth', kind: 'terrain', level: 16, x: 0, y: 0, inputs: 1, rebuild: true },
        ],
        ledger: '', commit: '',
      };
      expect(tilesFor(plan, 'Commonwealth', 32)).toHaveLength(1);
      expect(tilesFor(plan, 'Commonwealth', 8)).toHaveLength(0);
    });
  });

  describe('LodPanel verify', () => {
    it('judges the tiles on disk against the stored ledger and lists the ones that need action', async () => {
      const host = installHost();
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      localStorage.setItem('lod.dataDir', 'C:\\Data');
      localStorage.setItem('lod.ledger', 'terrain 32 0 0 4\n');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });

      fireEvent.click(screen.getByText('Verify tiles'));
      await screen.findByText('1 ok, 1 missing');
      expect(host.Verify).toHaveBeenCalledWith('C:\\Data\\Fallout4.esm', 'C:\\Data', '', 'terrain 32 0 0 4\n');
      const rows = screen.getByLabelText('Verify rows').querySelectorAll('.lod-drop-row');
      expect(Array.from(rows, row => row.textContent)).toEqual(['Commonwealthterrain 32 1,0missing']);
    });
  });

  describe('LodPanel candidates', () => {
    it('lists the objects that cannot enter object LOD, by reason', async () => {
      const host = installHost();
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      localStorage.setItem('lod.dataDir', 'C:\\Data');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });

      fireEvent.click(screen.getByText('Candidates'));
      await screen.findByText('3 of 5 reference(s) enter 2 tile(s)');
      expect(host.Candidates).toHaveBeenCalledWith('C:\\Data\\Fallout4.esm', 'C:\\Data', '', 'Commonwealth',
                                                    expect.any(Number));
      const rows = screen.getByLabelText('Candidate skips').querySelectorAll('.lod-drop-row');
      expect(Array.from(rows, row => row.textContent)).toEqual(['noMesh2']);
    });
  });

  describe('LodPanel level scope', () => {
    it('discards an in-flight plan if the settings data folder arrives later', async () => {
      const host = installHost();
      let finishSettings: (value: string) => void = () => {};
      let finishPlan: (value: string) => void = () => {};
      const plan = await host.Plan('A.esm', '', '', '');
      host.Plan = vi.fn(() => new Promise<string>(resolve => { finishPlan = resolve; }));
      Object.assign(window.chrome!.webview!.hostObjects!, { settings: { GetSettings: () => new Promise(resolve => { finishSettings = resolve; }) } });
      localStorage.setItem('lod.pluginPaths', 'A.esm');
      render(<LodPanel onClose={() => {}} />);
      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      await waitFor(() => expect(host.Plan).toHaveBeenCalled());
      await act(async () => { finishSettings(JSON.stringify({ DataFolder: 'NewData' })); });
      await act(async () => { finishPlan(plan); });
      expect((screen.getByText('Record baked tiles') as HTMLButtonElement).disabled).toBe(true);
    });
    it('invalidates a plan when its input paths change', async () => {
      installHost();
      localStorage.setItem('lod.pluginPaths', 'A.esm');
      localStorage.setItem('lod.dataDir', 'Data');
      render(<LodPanel onClose={() => {}} />);
      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      await screen.findByText(/planned \d+ tile\(s\)/);
      expect((screen.getByText('Record baked tiles') as HTMLButtonElement).disabled).toBe(false);
      fireEvent.change(screen.getByLabelText('Archives (one path per line, optional)'), { target: { value: 'new.ba2' } });
      expect((screen.getByText('Record baked tiles') as HTMLButtonElement).disabled).toBe(true);
    });

    it('stops polling when the panel unmounts during generation', async () => {
      const host = installHost();
      host.GenerateScoped = vi.fn(() => new Promise<string>(() => {}));
      localStorage.setItem('lod.pluginPaths', 'A.esm');
      localStorage.setItem('lod.dataDir', 'Data');
      const { unmount } = render(<LodPanel onClose={() => {}} />);
      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      await screen.findByText(/planned \d+ tile\(s\)/);
      fireEvent.click(screen.getByText('Generate level'));
      await waitFor(() => expect(host.Progress).toHaveBeenCalled(), { timeout: 2000 });
      unmount();
      const calls = vi.mocked(host.Progress).mock.calls.length;
      await new Promise(resolve => setTimeout(resolve, 600));
      expect(host.Progress).toHaveBeenCalledTimes(calls);
    });

    it('bakes only the selected level, shows host progress and cancels through the host', async () => {
      const host = installHost();
      let release: (text: string) => void = () => {};
      host.GenerateScoped = vi.fn(() => new Promise<string>(resolve => { release = resolve; }));
      host.Progress = vi.fn(async () => JSON.stringify({ done: 1, total: 2, kind: 'terrain', level: 32 }));
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      localStorage.setItem('lod.dataDir', 'C:\\Data');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      await screen.findByText(/planned \d+ tile\(s\)/);

      fireEvent.click(screen.getByText('Generate level'));
      await screen.findByText('1 of 2 tile(s) processed (terrain)', undefined, { timeout: 4000 });
      expect(host.GenerateScoped).toHaveBeenCalledWith('C:\\Data\\Fallout4.esm', 'C:\\Data', '', 'Commonwealth',
                                                       expect.any(String), true, 32, 32);

      fireEvent.click(screen.getByText('Cancel'));
      expect(host.CancelScoped).toHaveBeenCalledTimes(1);

      release(JSON.stringify({
        report: {
          apply: true, cancelled: true, written: 1,
          tiles: [{ world: 'Commonwealth', kind: 'terrain', level: 32, x: 0, y: 0, status: 'written', bytes: 4096 }],
        },
        ledger: 'terrain 32 0 0 4\n',
      }));
      await screen.findByText(/cancelled after 1 tile\(s\)/);
      expect(localStorage.getItem('lod.ledger')).toBe('terrain 32 0 0 4\n');
    });

    it('clears the scoped progress line and the Cancel button once the run resolves', async () => {
      const host = installHost();
      let release: (text: string) => void = () => {};
      host.GenerateScoped = vi.fn(() => new Promise<string>(resolve => { release = resolve; }));
      host.Progress = vi.fn(async () => JSON.stringify({ done: 1, total: 2, kind: 'terrain', level: 32 }));
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      localStorage.setItem('lod.dataDir', 'C:\\Data');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      await screen.findByText(/planned \d+ tile\(s\)/);
      expect(screen.queryByText('Cancel')).toBeNull();

      fireEvent.click(screen.getByText('Generate level'));
      await screen.findByText('1 of 2 tile(s) processed (terrain)', undefined, { timeout: 4000 });

      release(JSON.stringify({
        report: { apply: true, written: 1, tiles: [{ world: 'Commonwealth', kind: 'terrain', level: 32, x: 0, y: 0,
          status: 'written', bytes: 4096 }] },
        ledger: 'terrain 32 0 0 4\n',
      }));
      await screen.findByLabelText('Generate report');
      await waitFor(() => expect(screen.queryByLabelText('Scoped progress')).toBeNull());
      expect(screen.queryByText('Cancel')).toBeNull();
    });
  });

  describe('LodPanel world scope', () => {
    it('bakes and verifies only the selected world', async () => {
      const host = installHost();
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      localStorage.setItem('lod.dataDir', 'C:\\Data');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      await screen.findByText(/planned \d+ tile\(s\)/);

      fireEvent.click(screen.getByText('Generate world'));
      await screen.findByLabelText('Generate report');
      expect(host.GenerateWorld).toHaveBeenCalledWith('C:\\Data\\Fallout4.esm', 'C:\\Data', '', 'Commonwealth',
                                                      expect.any(String), true);

      fireEvent.click(screen.getByText('Verify world'));
      await screen.findByText('2 ok');
      expect(host.VerifyWorld).toHaveBeenCalledWith('C:\\Data\\Fallout4.esm', 'C:\\Data', '', 'Commonwealth',
                                                    'terrain 32 0 0 4\nterrain 32 1 0 9\n');
    });
  });

  describe('LodPanel rebake plan', () => {
    it('plans the selected world and level, reports the pending count and records a baked ledger', async () => {
      const host = installHost();
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      localStorage.setItem('lod.dataDir', 'C:\\Data');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });

      fireEvent.click(screen.getByText('Plan rebakes'));
      const record = screen.getByText('Record baked tiles').closest('button')!;
      await screen.findByText('1 of 2 tile(s) need a rebake');
      expect(host.Plan).toHaveBeenCalledWith('C:\\Data\\Fallout4.esm', 'C:\\Data', '', '');

      await screen.findByText('1 of 2 tile(s) need a rebake');
      expect(record.disabled).toBe(false);

      fireEvent.click(record);
      await screen.findByText('Recorded the baked tiles in the ledger.');
      expect(host.Commit).toHaveBeenCalledWith('terrain 32 1 0 9\n', 'terrain 32 0 0 4\n');
      expect(localStorage.getItem('lod.ledger')).toBe('terrain 32 0 0 4\nterrain 32 1 0 9\n');
      expect(screen.getByText('Generate tiles').closest('button')!.disabled).toBe(true);
      expect(screen.getByText('Dry run').closest('button')!.disabled).toBe(true);
    });

    it('refuses to record baked tiles before a plan produced commit lines', async () => {
      installHost();
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      render(<LodPanel onClose={() => {}} />);

      expect(screen.getByText('Record baked tiles').closest('button')!.disabled).toBe(true);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      expect(screen.getByText('Record baked tiles').closest('button')!.disabled).toBe(true);
    });

    it('dry-runs the planned tiles without adopting the writer ledger', async () => {
      const host = installHost();
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      localStorage.setItem('lod.dataDir', 'C:\\Data');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      await screen.findByText('1 of 2 tile(s) need a rebake');

      fireEvent.click(screen.getByText('Dry run').closest('button')!);
      await screen.findByText('1 tile(s) would be written (2 unsupported object(s)), 0 unreadable world(s)');
      expect(host.Generate).toHaveBeenCalledWith('C:\\Data\\Fallout4.esm', 'C:\\Data', '', 'terrain 32 1 0 9\n', false);
      const rows = screen.getByLabelText('Generate report').querySelectorAll('.lod-report-row');
      expect(Array.from(rows, row => row.textContent)).toEqual(['would-writeCommonwealthterrain320,00 B']);
      expect(localStorage.getItem('lod.ledger')).toBeNull();
      expect(screen.getByText('Generate tiles').closest('button')!.disabled).toBe(false);
    });

    it('writes through the apply gate and adopts only the ledger the writer committed', async () => {
      const host = installHost();
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      localStorage.setItem('lod.dataDir', 'C:\\Data');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      await screen.findByText('1 of 2 tile(s) need a rebake');

      const apply = screen.getByText('Generate tiles').closest('button')!;
      fireEvent.click(apply);
      await screen.findByText('1 tile(s) written, 0 failed (2 unsupported object(s))');
      expect(host.Generate).toHaveBeenCalledWith('C:\\Data\\Fallout4.esm', 'C:\\Data', '', 'terrain 32 1 0 9\n', true);
      const rows = screen.getByLabelText('Generate report').querySelectorAll('.lod-report-row');
      expect(Array.from(rows, row => row.textContent)).toEqual(['writtenCommonwealthterrain320,04096 B']);
      const drops = screen.getByLabelText('Object drops').querySelectorAll('.lod-drop-row');
      expect(Array.from(drops, row => row.textContent)).toEqual(['unsupported_base1', 'malformed1']);
      expect(screen.getByText('2 object(s) skipped, by reason')).toBeTruthy();
      expect(localStorage.getItem('lod.ledger')).toBe('terrain 32 0 0 4\nterrain 32 1 0 9\n');
      await screen.findByText('0 of 2 tile(s) need a rebake');
      expect(apply.disabled).toBe(true);
      expect(screen.getByText('Record baked tiles').closest('button')!.disabled).toBe(true);
    });

    it('keeps a tile the writer failed on pending, unrecorded and ready for a retry', async () => {
      const host = installHost([1], '');
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      localStorage.setItem('lod.dataDir', 'C:\\Data');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      await screen.findByText('2 of 2 tile(s) need a rebake');

      const apply = screen.getByText('Generate tiles').closest('button')!;
      fireEvent.click(apply);
      await screen.findByText('1 tile(s) written, 1 failed (2 unsupported object(s))');
      expect(localStorage.getItem('lod.ledger')).toBe('terrain 32 0 0 4\n');
      await screen.findByText('1 of 2 tile(s) need a rebake');
      expect(apply.disabled).toBe(false);
      expect(screen.getByText('Record baked tiles').closest('button')!.disabled).toBe(true);

      fireEvent.click(apply);
      await screen.findByText('0 tile(s) written, 1 failed (2 unsupported object(s))');
      expect(host.Generate).toHaveBeenLastCalledWith(
        'C:\\Data\\Fallout4.esm',
        'C:\\Data',
        '',
        'terrain 32 0 0 4\n',
        true,
      );
    });

    it('keeps a writer failure visible instead of reporting a successful bake', async () => {
      const host = installHost();
      host.Generate = vi.fn(async () => 'Error: LOD tile write failed');
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      localStorage.setItem('lod.dataDir', 'C:\\Data');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      await screen.findByText('1 of 2 tile(s) need a rebake');

      fireEvent.click(screen.getByText('Generate tiles').closest('button')!);
      await screen.findByText('LOD tile write failed');
      expect(localStorage.getItem('lod.ledger')).toBeNull();
    });

    it('refuses an apply reply that carries no ledger and keeps the stored one', async () => {
      const host = installHost();
      host.Generate = vi.fn(async () => JSON.stringify({ report: { apply: true, written: 1, tiles: [] } }));
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      localStorage.setItem('lod.dataDir', 'C:\\Data');
      localStorage.setItem('lod.ledger', 'terrain 32 1 0 9\n');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      await screen.findByText('1 of 2 tile(s) need a rebake');

      fireEvent.click(screen.getByText('Generate tiles').closest('button')!);
      await screen.findByText('LOD generate: expected a ledger');
      expect(localStorage.getItem('lod.ledger')).toBe('terrain 32 1 0 9\n');
    });

    it('shows a host failure instead of an empty plan', async () => {
      const host = installHost();
      host.Plan = vi.fn(async () => 'Error: LOD settings unreadable');
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      await screen.findByText('LOD settings unreadable');
    });

    it('previews each tile through the writer of its own kind', async () => {
      const host = installHost();
      host.Plan = vi.fn(async () => JSON.stringify({
        plan: [
          { world: 'commonwealth', kind: 'terrain', level: 32, x: 1, y: 0, inputs: 9, rebuild: true },
          { world: 'commonwealth', kind: 'object', level: 32, x: 0, y: 0, inputs: 4, rebuild: true },
        ],
        ledger: '',
        commit: 'commonwealth|object|32|0|0 4\n',
      }));
      localStorage.setItem('lod.pluginPaths', 'C:\\Data\\Fallout4.esm');
      localStorage.setItem('lod.dataDir', 'C:\\Data');
      render(<LodPanel onClose={() => {}} />);

      fireEvent.click(screen.getByText('Load worlds'));
      await screen.findByRole('option', { name: 'Commonwealth' });
      fireEvent.click(screen.getByText('Plan rebakes'));
      fireEvent.click(await screen.findByText('object'));
      fireEvent.click(screen.getByText('Preview tile'));
      await screen.findByText(/previewed object level 32/);
      expect(host.Preview).toHaveBeenLastCalledWith(
        'C:\\Data\\Fallout4.esm', 'C:\\Data', '', 'commonwealth', 32, 0, 0, true);

      fireEvent.click(screen.getByText('terrain'));
      fireEvent.click(screen.getByText('Preview tile'));
      await screen.findByText(/previewed terrain level 32/);
      expect(host.Preview).toHaveBeenLastCalledWith(
        'C:\\Data\\Fallout4.esm', 'C:\\Data', '', 'commonwealth', 32, 1, 0, false);
    });
  });
});

describe('lodClient', () => {
  describe('parseWorlds', () => {
    it('keeps the picker fields and defaults missing ranges', () => {
      const worlds = parseWorlds(
        '[{"name":"Commonwealth","southwestX":-96,"southwestY":-96,"stride":256,"levelMin":4,"levelMax":32},' +
          '{"name":"FarHarbor","stride":128}]',
      );
      expect(worlds).toHaveLength(2);
      expect(worlds[0]).toEqual({
        name: 'Commonwealth',
        southwestX: -96,
        southwestY: -96,
        stride: 256,
        levelMin: 4,
        levelMax: 32,
      });
      expect(worlds[1].levelMin).toBe(0);
    });

    it('rejects a world without a stride and a host error string', () => {
      expect(() => parseWorlds('[{"name":"Broken"}]')).toThrow(/stride/);
      expect(() => parseWorlds('Error: LOD settings unreadable')).toThrow(/LOD settings unreadable/);
      expect(() => parseWorlds('{}')).toThrow(/array/);
    });
  });

  describe('parsePlan', () => {
    it('keeps rebuild flags and the ledger and commit text', () => {
      const plan = parsePlan(
        '{"plan":[{"world":"Commonwealth","kind":"terrain","level":4,"x":0,"y":0,"inputs":42,"rebuild":true}],' +
          '"ledger":"a 1\\nb 2\\n","commit":"a 1\\n"}',
      );
      expect(plan.plan).toHaveLength(1);
      expect(plan.plan[0]).toMatchObject({ world: 'Commonwealth', level: 4, inputs: 42, rebuild: true });
      expect(plan.ledger).toBe('a 1\nb 2\n');
      expect(plan.commit).toBe('a 1\n');
    });

    it('rejects a tile without coordinates-shaped fields', () => {
      expect(() => parsePlan('{"plan":[{"world":"Commonwealth"}]}')).toThrow(/level/);
    });
  });

  describe('describeProgress', () => {
    it('reports the pending count and the empty case', () => {
      expect(describeProgress(0, 0)).toBe('no tiles');
      expect(describeProgress(3525, 12)).toBe('12 of 3525 tile(s) need a rebake');
    });
  });

  describe('parseVerify', () => {
    it('keeps tile and atlas states apart and defaults absent counters', () => {
      const report = parseVerify(JSON.stringify({
        missing: 2,
        ok: 7,
        stale: 1,
        tiles: [
          { world: 'Commonwealth', kind: 'terrain', level: 4, x: 0, y: 0, state: 'missing', local: 'missing',
            ledger: 'stale', bytes: 0, inArchive: false },
          { world: 'Commonwealth', kind: 'object', level: 8, x: 0, y: 0, state: 'ok', local: 'present',
            ledger: 'current', bytes: 4096, inArchive: true },
          { world: 'Commonwealth', kind: 'object', level: 16, x: 0, y: 0, state: 'empty', local: 'unknown',
            ledger: 'stale', bytes: 0, inArchive: false },
        ],
        texturesMissing: 1,
        textures: [
          { world: 'Commonwealth', kind: 'texture', map: 'diffuse', state: 'missing', ledger: 'stale', bytes: 0 },
        ],
      }));
      expect(report.partial).toBe(0);
      expect(report.unverified).toBe(0);
      expect(report.tiles.map(tile => tile.state)).toEqual(['missing', 'ok', 'empty']);
      expect(report.tiles[1].inArchive).toBe(true);
      expect(report.textures[0].map).toBe('diffuse');
      expect(verifyProblems(report).map(tile => tile.state)).toEqual(['missing']);
      expect(describeVerify(report)).toBe('7 ok, 2 missing, 1 stale, 1 atlas map(s) missing');
    });

    it('rejects a host failure and a tile without a state', () => {
      expect(() => parseVerify('Error: LOD atlas row unreadable')).toThrow(/atlas row unreadable/);
      expect(() => parseVerify('{"tiles":[{"world":"Commonwealth"}]}')).toThrow(/state/);
      expect(() => parseVerify('{"textures":[{"world":"Commonwealth"}]}')).toThrow(/map/);
    });
  });

  describe('parseCandidates', () => {
    it('keeps every skip reason that happened and refuses a candidate without a reference', () => {
      const candidates = parseCandidates(JSON.stringify({
        world: 'Commonwealth',
        level: 8,
        tiles: 4,
        counts: { referencesSeen: 9, included: 3, skipped: { noMesh: 4, multirefParent: 2, other: 0 } },
        candidates: [{ reference: 'Fallout4.esm:0x1234', base: 'Fallout4.esm:0x5678', mesh: 'Architecture\\A.nif' }],
      }));
      expect(candidates.included).toBe(3);
      expect(candidates.tiles).toBe(4);
      expect(candidates.skipped).toEqual([{ reason: 'noMesh', count: 4 }, { reason: 'multirefParent', count: 2 }]);
      expect(describeCandidates(candidates)).toBe('3 of 9 reference(s) enter 4 tile(s)');
      expect(() => parseCandidates('{"candidates":[{"base":"Fallout4.esm:0x1"}]}')).toThrow(/reference/);
      expect(() => parseCandidates('Error: no LOD settings for this world')).toThrow(/no LOD settings/);
    });
  });

  describe('sameWorld', () => {
    it('folds case because plan worlds are lower-cased', () => {
      expect(sameWorld('testworld', 'TestWorld')).toBe(true);
      expect(sameWorld('TestWorld', 'Commonwealth')).toBe(false);
    });
  });

  describe('hostFailure', () => {
    it('only flags host error strings', () => {
      expect(hostFailure('[]')).toBeNull();
      expect(hostFailure('Error: nope')).toBe('nope');
    });
  });
});

describe('lodGenerate', () => {
  const MIXED_RUN = JSON.stringify({
    report: {
      apply: true,
      written: 4,
      unsupportedCandidates: 2,
      objectDrops: { multiref_child: 3, unsupported_base: 2, no_lod_model: 0 },
      texturesWritten: 3,
      terrainTexturesWritten: 8,
      empty: 2,
      atlasEntries: 12,
      atlasMissingTextures: 1,
      objectMissingMeshes: 1,
      textures: [
        { world: 'Commonwealth', kind: 'texture', map: 'diffuse', side: 2048, status: 'written', bytes: 1024 },
        { world: 'Commonwealth', kind: 'texture', map: 'normal', side: 2048, status: 'failed', bytes: 0, error: 'bake failed' },
      ],
      tiles: [
        { world: 'Commonwealth', kind: 'terrain', level: 32, x: 0, y: 0, status: 'written', bytes: 4096 },
        { world: 'Commonwealth', kind: 'object', level: 4, x: 0, y: 0, status: 'written', bytes: 8192 },
      ],
    },
    ledger: 'terrain 32 0 0 4\nobject 4 0 0 7\n',
  });

  const CLEAN_RUN = JSON.stringify({ report: { apply: true, tiles: [], textures: [] }, ledger: '' });

  describe('parseGenerate', () => {
    it('reads a summary with omitted counters as zero and keeps the tile, atlas and object counts apart', () => {
      const result = parseGenerate(MIXED_RUN);
      expect(result.report).toEqual({
        apply: true,
        written: 4,
        wouldWrite: 0,
        unsupportedCandidates: 2,
        objectDrops: [
          { reason: 'multiref_child', count: 3 },
          { reason: 'unsupported_base', count: 2 },
        ],
        failed: 0,
        unreadableWorlds: 0,
        empty: 2,
        atlasEntries: 12,
        atlasMissingTextures: 1,
        atlasClampedShapes: 0,
        objectMissingMeshes: 1,
        objectDroppedTriangles: 0,
        objectsSkipped: '',
        cancelled: false,
        texturesWritten: 3,
        texturesSkipped: 0,
        terrainTexturesWritten: 8,
        terrainTexturesSkipped: 0,
        terrainTexturesEmpty: 0,
        textures: [
          { world: 'Commonwealth', kind: 'texture', map: 'diffuse', side: 2048, status: 'written', bytes: 1024, error: '' },
          { world: 'Commonwealth', kind: 'texture', map: 'normal', side: 2048, status: 'failed', bytes: 0, error: 'bake failed' },
        ],
        tiles: [
          { world: 'Commonwealth', kind: 'terrain', level: 32, x: 0, y: 0, status: 'written', bytes: 4096, error: '' },
          { world: 'Commonwealth', kind: 'object', level: 4, x: 0, y: 0, status: 'written', bytes: 8192, error: '' },
        ],
      });
      expect(result.ledger).toBe('terrain 32 0 0 4\nobject 4 0 0 7\n');
      expect(result.report.textures.filter(texture => texture.status === 'failed')).toEqual([
        { world: 'Commonwealth', kind: 'texture', map: 'normal', side: 2048, status: 'failed', bytes: 0, error: 'bake failed' },
      ]);
      expect(describeGenerate(result.report)).toBe(
        '4 tile(s) written, 0 failed (2 unsupported object(s)), 2 empty tile(s), 11 texture map(s) written, ' +
        '1 missing mesh(es), 1 missing atlas source(s)',
      );
      expect(parseGenerate(CLEAN_RUN).report.written).toBe(0);
      expect(describeGenerate(parseGenerate(CLEAN_RUN).report)).toBe(
        '0 tile(s) written, 0 failed (0 unsupported object(s))',
      );
    });

    it('keeps an unreadable-world count readable when only it and the tile count are present', () => {
      const report = parseGenerate(JSON.stringify({
        report: { apply: true, written: 1, failed: 1, unreadableWorlds: 2, tiles: [] },
        ledger: '',
      })).report;
      expect(describeGenerate(report)).toBe(
        '1 tile(s) written, 1 failed (0 unsupported object(s)), 2 unreadable world(s)',
      );
      expect(report.textures).toEqual([]);
      expect(report.empty).toBe(0);
    });

    it('shows the reason a partial level scope skipped the object stage', () => {
      const report = parseGenerate(JSON.stringify({
        report: { apply: true, written: 2, objectsSkipped: 'level scope', scope: { levelMin: 8, levelMax: 8 }, tiles: [] },
        ledger: '',
      })).report;
      expect(report.objectsSkipped).toBe('level scope');
      expect(describeGenerate(report)).toBe(
        '2 tile(s) written, 0 failed (0 unsupported object(s)), object tiles skipped (level scope)',
      );
      expect(parseGenerate(CLEAN_RUN).report.objectsSkipped).toBe('');
    });
  });
});
