import { describe, expect, it, vi } from 'vitest';
import { handleDataFilesCall } from '../core/dataFilesCompat';

interface TestItem {
  relativePath?: string;
  extension?: string;
  size?: number;
  source?: string;
  archivePath?: string | null;
  winner?: { kind?: string; label?: string; archivePath?: string | null } | null;
}

const ITEMS: TestItem[] = [
  {
    relativePath: 'Scripts\\Quest.psc',
    extension: '.PSC',
    size: 128,
    source: 'archive',
    archivePath: 'C:/Game/Data/Base - Main.ba2',
    winner: { kind: 'loose', label: 'Loose (ModA)', archivePath: null },
  },
  { relativePath: 'scripts/quest.pex', extension: 'pex', size: 64, source: 'archive', archivePath: 'C:/Game/Data/Base - Main.ba2' },
  {
    relativePath: 'scripts/quest2.psc',
    extension: 'psc',
    size: 32,
    source: 'loose',
    archivePath: 'C:/Game/Data/Extra.ba2',
    winner: { kind: 'loose', label: 'Loose (ModA)' },
  },
  {
    relativePath: 'scripts/deep/other.psc',
    extension: 'psc',
    size: 10,
    source: 'loose',
    archivePath: null,
    winner: null,
  },
  { relativePath: 'docs/readme.txt', extension: 'txt', size: 8, source: 'loose', archivePath: null, winner: { label: 'Data' } },
];

function listAssetsReply(items: TestItem[] = ITEMS) {
  return {
    roots: ['C:/MO2/mods/ModA', 'C:/Game/Data'],
    items,
  };
}

describe('dataFilesCompat provider mapping and filtering', () => {
  it('maps Rust ListAssets winners, archives and sizes into dataFiles rows and filters them', async () => {
    const invokeRpc = vi.fn(async (target: string, method: string, args: unknown[]) => {
      expect(target).toBe('assets');
      expect(method).toBe('ListAssets');
      expect(args[2]).toBe(2000);
      expect(args[3]).toBe(false);
      return listAssetsReply();
    });

    const raw = await handleDataFilesCall('Query', [{
      extensions: ['.psc'], text: '', folder: '', provider: '', offset: 0, limit: 10,
    }], invokeRpc);
    expect(invokeRpc).toHaveBeenCalledWith('assets', 'ListAssets', ['scripts', '', 2000, false]);
    expect(JSON.parse(raw)).toEqual({
      generation: 1,
      entries: 5,
      noData: false,
      namelessArchives: [],
      total: 3,
      matched: 3,
      offset: 0,
      directFiles: 0,
      truncated: false,
      folders: [{ path: 'scripts', name: 'scripts', count: 3 }],
      providers: [
        { name: 'Loose (ModA)', count: 2 },
        { name: 'Data', count: 1 },
      ],
      items: [
        { path: 'scripts/quest.psc', provider: 'Loose (ModA)', archive: 'Base - Main.ba2', size: 128 },
        { path: 'scripts/quest2.psc', provider: 'Loose (ModA)', archive: 'Extra.ba2', size: 32 },
        { path: 'scripts/deep/other.psc', provider: 'Data', archive: '', size: 10 },
      ],
    });
  });

  it('searches a single word through ListAssets and reports a truncated index', async () => {
    const invokeRpc = vi.fn(async () => ({ ...listAssetsReply(), truncated: true }));

    const raw = await handleDataFilesCall('Query', [{
      extensions: ['.psc'], text: 'Quest2', folder: '', provider: '', offset: 0, limit: 10,
    }], invokeRpc);

    expect(invokeRpc).toHaveBeenCalledWith('assets', 'ListAssets', ['scripts', 'quest2', 2000, false]);
    expect(JSON.parse(raw)).toMatchObject({ truncated: true, matched: 1 });
  });

  it('applies text, provider, folder, offset and limit filters on the mapped rows', async () => {
    const invokeRpc = vi.fn(async () => listAssetsReply());

    const providerRaw = await handleDataFilesCall('Query', [{
      extensions: ['psc'], text: '', folder: '', provider: 'data', offset: 0, limit: 10,
    }], invokeRpc);
    const providerPage = JSON.parse(providerRaw) as { matched: number; total: number; providers: Array<{ name: string; count: number }>; items: Array<{ path: string }> };
    expect(providerPage.matched).toBe(1);
    expect(providerPage.total).toBe(3);
    expect(providerPage.providers).toEqual([{ name: 'Loose (ModA)', count: 2 }, { name: 'Data', count: 1 }]);
    expect(providerPage.items).toEqual([{ path: 'scripts/deep/other.psc', provider: 'Data', archive: '', size: 10 }]);

    const textRaw = await handleDataFilesCall('Query', [{
      extensions: ['psc'], text: 'deep OTHER', folder: 'scripts/deep', provider: '', offset: 0, limit: 10,
    }], invokeRpc);
    const textPage = JSON.parse(textRaw) as { matched: number; directFiles: number; folders: unknown[]; items: Array<{ path: string }> };
    expect(textPage.matched).toBe(1);
    expect(textPage.directFiles).toBe(1);
    expect(textPage.folders).toEqual([]);
    expect(textPage.items.map(i => i.path)).toEqual(['scripts/deep/other.psc']);

    const pageRaw = await handleDataFilesCall('Query', [{
      extensions: ['psc'], text: '', folder: '', provider: '', offset: 1, limit: 1,
    }], invokeRpc);
    const page = JSON.parse(pageRaw) as { matched: number; offset: number; items: Array<{ path: string }> };
    expect(page.matched).toBe(3);
    expect(page.offset).toBe(1);
    expect(page.items.map(i => i.path)).toEqual(['scripts/quest2.psc']);
  });

  it('reports noData and the category count when the asset roots are empty', async () => {
    const invokeRpc = vi.fn(async () => ({ roots: [], items: [] }));
    const raw = await handleDataFilesCall('Query', [{ extensions: [], text: 'quest', folder: '', provider: '', offset: 0, limit: 10 }], invokeRpc);
    expect(invokeRpc).toHaveBeenCalledWith('assets', 'ListAssets', ['all', 'quest', 2000, false]);
    const page = JSON.parse(raw) as { noData: boolean; entries: number; total: number; matched: number; items: unknown[] };
    expect(page).toMatchObject({ noData: true, entries: 0, total: 0, matched: 0, items: [] });
  });
});

describe('dataFilesCompat status, refresh, materialize and failures', () => {
  it('maps Status, Refresh and Materialize onto the assets RPCs', async () => {
    const invokeRpc = vi.fn(async (target: string, method: string, args: unknown[]) => {
      expect(target).toBe('assets');
      if (method === 'GetAssetRoots') return { roots: [{ path: 'C:/Game/Data', kind: 'data' }] };
      if (method === 'ListAssets') return { roots: ['C:/Game/Data'], items: [] };
      if (method === 'ExtractAsset') {
        expect(args).toEqual(['scripts\\quest.psc', '', true, false, '', '']);
        return {
          relativePath: 'scripts\\quest.psc',
          outputPath: 'C:/Out/scripts/quest.psc',
          sourceKind: 'archive',
          providerPath: 'C:/Game/Data/Base - Main.ba2',
        };
      }
      throw new Error('Unexpected ' + method);
    });

    expect(JSON.parse(await handleDataFilesCall('Status', [], invokeRpc))).toEqual({ ready: true, noData: false, roots: 1 });
    expect(invokeRpc).toHaveBeenCalledWith('assets', 'GetAssetRoots', []);
    expect(JSON.parse(await handleDataFilesCall('Refresh', [], invokeRpc))).toEqual({ ok: true });
    expect(invokeRpc).toHaveBeenCalledWith('assets', 'ListAssets', ['all', '', 1, false, true]);
    expect(JSON.parse(await handleDataFilesCall('Materialize', ['scripts\\quest.psc'], invokeRpc))).toEqual({
      path: 'scripts/quest.psc',
      diskPath: 'C:/Out/scripts/quest.psc',
      archived: true,
      provider: 'Base - Main.ba2',
      archive: 'Base - Main.ba2',
    });
  });

  it('reports loose materialization without an archive and rejects an empty path', async () => {
    const invokeRpc = vi.fn(async () => ({
      relativePath: 'meshes/armor/cape.nif',
      outputPath: 'C:/Out/meshes/armor/cape.nif',
      sourceKind: 'loose',
      providerPath: 'C:/MO2/mods/ModA/meshes/armor/cape.nif',
    }));
    expect(JSON.parse(await handleDataFilesCall('Materialize', ['meshes/armor/cape.nif'], invokeRpc))).toEqual({
      path: 'meshes/armor/cape.nif',
      diskPath: 'C:/MO2/mods/ModA/meshes/armor/cape.nif',
      archived: false,
      provider: 'cape.nif',
      archive: '',
    });
    await expect(handleDataFilesCall('Materialize', ['  '], invokeRpc)).rejects.toThrow('dataFiles.Materialize: path is required');
    expect(invokeRpc).toHaveBeenCalledTimes(1);
  });

  it('passes conflicts, provider lists, skipped archives and a chosen source through to the assets RPCs', async () => {
    const invokeRpc = vi.fn(async (_target: string, method: string) => {
      if (method === 'ExtractAsset') return { outputPath: 'C:/Out/a.nif', sourceKind: 'loose', providerPath: 'C:/mods/Low/a.nif' };
      return {
        roots: ['C:/Game/Data'], partial: true, skippedArchives: ['Broken - Main.ba2'],
        items: [{
          relativePath: 'a.nif', extension: 'nif', size: 1,
          providers: [
            { kind: 'archive', label: 'High', fullPath: 'a.nif', archivePath: 'C:/mods/High/High - Main.ba2', isWinner: true },
            { kind: 'loose', label: 'Low', fullPath: 'C:/mods/Low/a.nif', archivePath: null, isWinner: false },
          ],
        }],
      };
    });

    const page = JSON.parse(await handleDataFilesCall('Query', [{ extensions: [], conflictsOnly: true }], invokeRpc));
    expect(invokeRpc).toHaveBeenLastCalledWith('assets', 'ListAssets', ['all', '', 2000, true]);
    expect(page).toMatchObject({ partial: true, skippedArchives: ['Broken - Main.ba2'] });
    expect(page.items[0].sources).toEqual([
      { kind: 'archive', label: 'High', path: 'C:/mods/High/High - Main.ba2', winner: true },
      { kind: 'loose', label: 'Low', path: 'C:/mods/Low/a.nif', winner: false },
    ]);

    await handleDataFilesCall('Extract', ['a.nif', 'loose', 'C:/mods/Low/a.nif', false], invokeRpc);
    expect(invokeRpc).toHaveBeenLastCalledWith('assets', 'ExtractAsset', ['a.nif', '', false, false, 'loose', 'C:/mods/Low/a.nif']);
    await handleDataFilesCall('Materialize', ['a.nif', 'loose', 'C:/mods/Low/a.nif'], invokeRpc);
    expect(invokeRpc).toHaveBeenLastCalledWith('assets', 'ExtractAsset', ['a.nif', '', false, false, 'loose', 'C:/mods/Low/a.nif']);
    await handleDataFilesCall('Materialize', ['a.nif', 'archive', 'C:/mods/High/High - Main.ba2', true], invokeRpc);
    expect(invokeRpc).toHaveBeenLastCalledWith('assets', 'ExtractAsset',
      ['a.nif', '', true, false, 'archive', 'C:/mods/High/High - Main.ba2']);
  });

  it('surfaces RPC failures and unported methods instead of returning fake rows', async () => {
    const invokeRpc = vi.fn(async () => { throw new Error('assets.ListAssets: AssetStackFailed: bad archive'); });
    await expect(handleDataFilesCall('Query', [{ extensions: ['psc'] }], invokeRpc))
      .rejects.toThrow('assets.ListAssets: AssetStackFailed: bad archive');
    await expect(handleDataFilesCall('SaveLooseFile', [], invokeRpc))
      .rejects.toThrow('dataFiles.SaveLooseFile is not migrated to the Rust host yet.');
  });
});
