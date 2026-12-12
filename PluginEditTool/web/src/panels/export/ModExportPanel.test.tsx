import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import ModExportPanel from './ModExportPanel';
import { clearModChanges, recordModChange } from '../../core/modChangeLedger';

const exportMod = vi.hoisted(() => vi.fn());
const savePlugin = vi.hoisted(() => vi.fn());
const compileScript = vi.hoisted(() => vi.fn());
const stageFile = vi.hoisted(() => vi.fn());
const getPlugins = vi.hoisted(() => vi.fn());

const archiveMock = vi.hoisted(() => ({
  BrowseForFile: vi.fn(),
  BrowseForFolder: vi.fn(),
  BrowseForSave: vi.fn(),
  List: vi.fn(),
  ExtractFile: vi.fn(),
  ExtractSelected: vi.fn(),
  ExtractAll: vi.fn(),
  Compare: vi.fn(),
  Pack: vi.fn(),
  ExportMod: exportMod,
  ListFolderFiles: vi.fn(),
  OpenFolder: vi.fn(async () => ''),
}));

vi.mock('../../core/backend', () => ({
  getAppInterop: () => ({ GetPlugins: getPlugins }),
  getArchive: () => archiveMock,
  getBackend: () => ({ SavePlugin: savePlugin }),
  getPapyrus: () => ({ Compile: compileScript, StageDroppedFile: stageFile }),
}));

beforeEach(() => {
  clearModChanges();
  localStorage.clear();
  exportMod.mockReset();
  savePlugin.mockReset();
  compileScript.mockReset();
  stageFile.mockReset();
  getPlugins.mockReset();
  getPlugins.mockResolvedValue(JSON.stringify([
    { Name: 'Fallout4.esm', Path: 'D:\\FO4\\Data\\Fallout4.esm', Pending: false, ReadOnly: true },
    { Name: 'MyMod.esp', Path: 'E:\\Mods\\MyMod\\MyMod.esp', Pending: true, ReadOnly: false },
  ]));
  savePlugin.mockResolvedValue('Saved MyMod.esp');
  compileScript.mockResolvedValue('RESULT: 1 succeeded, 0 failed, of 1 file(s) (output -> C:\\Temp\\stage1)');
  stageFile.mockResolvedValue('C:\\Temp\\stage1\\stage.tmp');
  exportMod.mockResolvedValue(JSON.stringify({
    ok: true,
    modName: 'MyMod',
    format: 'ba2',
    outputDir: 'E:\\Export\\MyMod',
    pluginCount: 1,
    mainArchiveCount: 2,
    textureArchiveCount: 1,
    looseFileCount: 0,
    totalBytes: 4096,
    writtenFiles: [
      { path: 'E:\\Export\\MyMod\\MyMod.esp', kind: 'plugin', bytes: 1024 },
      { path: 'E:\\Export\\MyMod\\MyMod - Main.ba2', kind: 'ba2-main', entries: 2, bytes: 2048 },
      { path: 'E:\\Export\\MyMod\\MyMod - Textures.ba2', kind: 'ba2-textures', entries: 1, bytes: 1024 },
    ],
  }));
});

afterEach(() => {
  cleanup();
  clearModChanges();
  localStorage.clear();
});

describe('ModExportPanel', () => {
  it('syncs dirty plugins, compiles scripts, and exports BA2 archives or loose files', async () => {
    recordModChange({
      category: 'animation',
      label: 'WeaponBehavior.hkx',
      sourcePath: 'E:\\Mods\\MyMod\\Meshes\\Actors\\Character\\Behaviors\\WeaponBehavior.hkx',
      detail: 'Edited behavior graph',
    });
    recordModChange({
      category: 'script',
      label: 'MyQuest.psc',
      sourcePath: 'E:\\Mods\\MyMod\\Scripts\\Source\\User\\MyQuest.psc',
      detail: 'Edited quest script',
      needsCompile: true,
    });
    recordModChange({
      category: 'texture',
      label: 'Armor_d.dds',
      sourcePath: 'E:\\Mods\\MyMod\\Textures\\MyMod\\Armor_d.dds',
      detail: 'Edited diffuse texture',
    });

    render(<ModExportPanel onClose={() => {}} />);

    expect(await screen.findByText('MyMod.esp')).toBeTruthy();
    expect(screen.getByText('WeaponBehavior.hkx')).toBeTruthy();
    expect(screen.getByText('MyQuest.psc')).toBeTruthy();
    expect(screen.getByText('Armor_d.dds')).toBeTruthy();

    fireEvent.change(screen.getByPlaceholderText(/Choose folder for exported mod/), {
      target: { value: 'E:\\Export\\MyMod' },
    });

    fireEvent.click(screen.getByRole('button', { name: /Compile & Export Mod/i }));

    await waitFor(() => expect(exportMod).toHaveBeenCalledTimes(1));
    expect(savePlugin).toHaveBeenCalledWith('MyMod.esp', '');
    expect(compileScript).toHaveBeenCalledTimes(1);
    expect(compileScript.mock.calls[0][1]).toBe('C:\\Temp\\stage1');

    const payload = JSON.parse(exportMod.mock.calls[0][0]);
    expect(payload.modName).toBe('MyMod');
    expect(payload.format).toBe('ba2');
    expect(payload.plugins).toEqual([{ name: 'MyMod.esp', sourcePath: 'E:\\Mods\\MyMod\\MyMod.esp' }]);
    expect(payload.assets).toContainEqual({ sourcePath: 'C:\\Temp\\stage1\\MyQuest.pex', relativePath: 'Scripts\\MyQuest.pex' });
    expect(payload.assets.some((a: { sourcePath: string }) => a.sourcePath.endsWith('.psc'))).toBe(false);
    expect(payload.assets.some((a: { relativePath: string }) => a.relativePath === 'Textures\\MyMod\\Armor_d.dds')).toBe(true);

    expect(await screen.findByText(/Exported MyMod \(BA2 Archives\)/)).toBeTruthy();

    fireEvent.click(screen.getByRole('radio', { name: /Loose Files/i }));
    fireEvent.click(screen.getByRole('button', { name: /Compile & Export Mod/i }));
    await waitFor(() => expect(exportMod).toHaveBeenCalledTimes(2));
    expect(JSON.parse(exportMod.mock.calls[1][0]).format).toBe('loose');
  });

  // Detects: the exporter must send shared data on by default and pass the chosen split and compression mode.
  it('sends the BA2 pack options with the export request', async () => {
    render(<ModExportPanel onClose={() => {}} />);
    expect(await screen.findByText('MyMod.esp')).toBeTruthy();
    fireEvent.change(screen.getByPlaceholderText(/Choose folder for exported mod/), { target: { value: 'E:\\Export\\MyMod' } });
    fireEvent.click(screen.getByRole('button', { name: /Compile & Export Mod/i }));
    await waitFor(() => expect(exportMod).toHaveBeenCalledTimes(1));
    expect(JSON.parse(exportMod.mock.calls[0][0])).toMatchObject({
      compress: true, shareData: true, splitMb: 0, compressionMode: 'perType',
    });

    expect(screen.queryByText(/sResourceArchive2List/)).toBeNull();
    fireEvent.click(screen.getByLabelText(/Shared data/));
    fireEvent.change(screen.getByLabelText('Compression'), { target: { value: 'none' } });
    fireEvent.change(screen.getByLabelText('Split archive'), { target: { value: '2048' } });
    expect(screen.getByText(/sResourceArchive2List/)).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: /Compile & Export Mod/i }));
    await waitFor(() => expect(exportMod).toHaveBeenCalledTimes(2));
    expect(JSON.parse(exportMod.mock.calls[1][0])).toMatchObject({
      compress: false, shareData: false, splitMb: 2048, compressionMode: 'none',
    });
  });

  const addScript = () => recordModChange({
    category: 'script',
    label: 'MyQuest.psc',
    sourcePath: 'E:\\Mods\\MyMod\\Scripts\\Source\\User\\MyQuest.psc',
    needsCompile: true,
  });
  const exportScript = async () => {
    render(<ModExportPanel onClose={() => {}} />);
    await screen.findByText('MyMod.esp');
    fireEvent.click(screen.getByLabelText('Include MyMod.esp'));
    fireEvent.change(screen.getByPlaceholderText(/Choose folder for exported mod/), {
      target: { value: 'E:\\Export\\MyMod' },
    });
  };
  const clickExport = () => fireEvent.click(screen.getByRole('button', { name: /Compile & Export Mod/i }));

  it.each([
    'RESULT: 1 succeeded, 10 failed, of 11 file(s)',
    'RESULT: FAILED (output -> C:\\Temp\\stage1)',
    'RESULT: 0 succeeded, 0 failed, of 0 file(s)',
    '10 errors, compiled with 0 error notes',
  ])('does not export when the compile result is %s', async (result) => {
    addScript();
    compileScript.mockResolvedValue(result);
    await exportScript();
    clickExport();
    expect(await screen.findByText(/Papyrus compile failed for MyQuest\.psc/)).toBeTruthy();
    expect(exportMod).not.toHaveBeenCalled();
  });

  it('maps a namespaced script to its subfolder in staging and in the export', async () => {
    recordModChange({
      category: 'script',
      label: 'Bar.psc',
      sourcePath: 'E:\\Mods\\MyMod\\Scripts\\Source\\User\\Foo\\Bar.psc',
      needsCompile: true,
    });
    await exportScript();
    clickExport();
    await waitFor(() => expect(exportMod).toHaveBeenCalledTimes(1));
    expect(JSON.parse(exportMod.mock.calls[0][0]).assets).toEqual([
      { sourcePath: 'C:\\Temp\\stage1\\Foo\\Bar.pex', relativePath: 'Scripts\\Foo\\Bar.pex' },
    ]);
  });

  it('accepts the Creation Kit success line', async () => {
    addScript();
    compileScript.mockResolvedValue('RESULT: success (output -> C:\\Temp\\stage1)');
    await exportScript();
    clickExport();
    await waitFor(() => expect(exportMod).toHaveBeenCalledTimes(1));
  });

  it('ships the .psc only when sources are requested', async () => {
    addScript();
    await exportScript();
    fireEvent.click(screen.getByLabelText('Include .psc sources in the export'));
    clickExport();
    await waitFor(() => expect(exportMod).toHaveBeenCalledTimes(1));
    const withSources = JSON.parse(exportMod.mock.calls[0][0]);
    expect(withSources.assets.map((a: { relativePath: string }) => a.relativePath).sort()).toEqual([
      'Scripts\\MyQuest.pex',
      'Scripts\\Source\\User\\MyQuest.psc',
    ]);
  });

  it('refuses a script that has neither a compile nor sources to ship', async () => {
    addScript();
    await exportScript();
    fireEvent.click(screen.getByLabelText('Compile modified .psc Papyrus scripts before export'));
    clickExport();
    expect(await screen.findByText(/MyQuest\.psc has nothing to export/)).toBeTruthy();
    expect(exportMod).not.toHaveBeenCalled();
  });

  it('shows a plugin sync failure and keeps removed plugins removed on later syncs', async () => {
    getPlugins.mockRejectedValueOnce(new Error('boom'));
    render(<ModExportPanel onClose={() => {}} />);
    expect(await screen.findByText(/Could not read loaded plugins: boom/)).toBeTruthy();

    fireEvent.click(screen.getByRole('button', { name: /Sync plugins/i }));
    expect(await screen.findByText('MyMod.esp')).toBeTruthy();
    fireEvent.click(screen.getByTitle('Remove from export list'));
    expect(screen.queryByText('MyMod.esp')).toBeNull();

    const before = getPlugins.mock.calls.length;
    fireEvent.click(screen.getByRole('button', { name: /Sync plugins/i }));
    await waitFor(() => expect(getPlugins.mock.calls.length).toBe(before + 1));
    expect(screen.queryByText('MyMod.esp')).toBeNull();
  });
});
