import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import DataFileBrowser from './DataFileBrowser';
import type { DataFilesQuery } from '../core/backend';

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

const FILES = [
  { path: 'meshes/armor/cape.nif', provider: 'ModHigh', archive: 'ModHigh - Main.ba2', size: 3 },
  { path: 'meshes/armor/helmet.nif', provider: 'ModHigh', archive: 'ModHigh - Main.ba2', size: 4 },
  { path: 'meshes/armor/vest.nif', provider: 'ModLow', archive: '', size: 5 },
  { path: 'meshes/weapons/pistol.nif', provider: 'Data', archive: 'Fallout4 - Meshes.ba2', size: 6 },
];

// A stand-in for the native index: same folder, word and mod rules, over a fixed winner list.
function fakeQuery(query: DataFilesQuery, noData = false) {
  const folder = query.folder ?? '';
  const prefix = folder ? `${folder}/` : '';
  const words = (query.text ?? '').toLowerCase().split(/\s+/).filter(Boolean);
  const inFolder = FILES.filter(row => row.path.startsWith(prefix) && words.every(word => row.path.includes(word)));
  const matched = inFolder.filter(row => !query.provider || row.provider === query.provider);
  const counts = new Map<string, number>();
  let directFiles = 0;
  for (const row of matched) {
    const rest = row.path.slice(prefix.length);
    const slash = rest.indexOf('/');
    if (slash < 0) directFiles += 1;
    else counts.set(rest.slice(0, slash), (counts.get(rest.slice(0, slash)) ?? 0) + 1);
  }
  const providers = [...new Set(inFolder.map(row => row.provider))].map(name => ({ name, count: inFolder.filter(row => row.provider === name).length }));
  const offset = query.offset ?? 0;
  return JSON.stringify({
    generation: 1, entries: noData ? 0 : FILES.length, noData, namelessArchives: [],
    total: noData ? 0 : FILES.length, matched: noData ? 0 : matched.length, offset, directFiles,
    folders: noData ? [] : [...counts].map(([name, count]) => ({ path: prefix + name, name, count })),
    providers: noData ? [] : providers,
    items: noData ? [] : matched.slice(offset, offset + (query.limit ?? 400)),
  });
}

function stubDataFiles(noData = false) {
  const dataFiles = {
    Query: vi.fn(async (query: DataFilesQuery) => fakeQuery(query, noData)),
    Materialize: vi.fn(),
    Status: vi.fn(),
    Refresh: vi.fn(),
  };
  vi.stubGlobal('chrome', { webview: { hostObjects: { dataFiles } } });
  return dataFiles;
}

describe('DataFileBrowser', () => {
  // Regression: the NIF list opened on a lone "meshes" folder instead of its categories, or the counts did not match the files.
  it('steps past the lone top folder and lists each category with its file count', async () => {
    const dataFiles = stubDataFiles();
    render(<DataFileBrowser extensions={['.nif']} kind="NIF" onPick={() => {}} />);

    await waitFor(() => expect(dataFiles.Query).toHaveBeenCalledWith(expect.objectContaining({ extensions: ['.nif'], folder: 'meshes' })));
    const categories = await screen.findByRole('list', { name: 'NIF categories' });
    await waitFor(() => expect(categories.textContent).toContain('armor 3'));
    expect(categories.textContent).toContain('weapons 1');
    expect(screen.getByText('4 of 4 NIF files')).toBeTruthy();

    fireEvent.click(screen.getByRole('button', { name: /weapons/ }));
    await waitFor(() => expect(screen.getByText('1 of 4 NIF files')).toBeTruthy());
    fireEvent.click(screen.getByRole('button', { name: 'All .nif' }));
    await waitFor(() => expect(screen.getByText('4 of 4 NIF files')).toBeTruthy());
    expect(dataFiles.Query).toHaveBeenLastCalledWith(expect.objectContaining({ folder: '' }));
  });

  // Regression: search ran in the page over a partial list, or picking a row lost which mod or archive supplies the file.
  it('sends search words and the mod filter to the index and hands back the picked row', async () => {
    const dataFiles = stubDataFiles();
    const onPick = vi.fn();
    render(<DataFileBrowser extensions={['.nif']} kind="NIF" onPick={onPick} />);
    await screen.findByText('4 of 4 NIF files');

    fireEvent.change(screen.getByLabelText('Search NIF files'), { target: { value: '  armor HELM ' } });
    await waitFor(() => expect(dataFiles.Query).toHaveBeenCalledWith(expect.objectContaining({ text: 'armor HELM' })));
    fireEvent.change(screen.getByLabelText('Search NIF files'), { target: { value: 'armor' } });
    await waitFor(() => expect(screen.getByText('3 of 4 NIF files')).toBeTruthy());

    fireEvent.change(screen.getByLabelText('Filter by mod'), { target: { value: 'ModLow' } });
    await waitFor(() => expect(screen.getByText('1 of 4 NIF files')).toBeTruthy());
    expect(dataFiles.Query).toHaveBeenLastCalledWith(expect.objectContaining({ provider: 'ModLow', text: 'armor' }));

    await act(async () => { fireEvent.click(screen.getByTitle(/meshes\/armor\/vest\.nif/)); });
    expect(onPick).toHaveBeenCalledWith(FILES[2]);
    expect(dataFiles.Query.mock.calls.filter(([query]) => query.refresh)).toEqual([]);
  });

  // Regression: with nothing loaded the list sat empty with no hint of what to do.
  it('asks for a Data folder or MO2 profile when nothing is loaded and rescans on request', async () => {
    const dataFiles = stubDataFiles(true);
    render(<DataFileBrowser extensions={['.swf']} kind="SWF" onPick={() => {}} />);
    expect(await screen.findByText('Load a Data folder or MO2 profile first, then press Rescan.')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: /Rescan/ }));
    await waitFor(() => expect(dataFiles.Query).toHaveBeenLastCalledWith(expect.objectContaining({ refresh: true })));
  });

  // Regression: a losing copy of a contested file could not be previewed or extracted, and conflicts could not be listed.
  it('lists conflicts only and opens or extracts a chosen source of a contested file', async () => {
    const dataFiles = stubContested();
    const onPickSource = vi.fn();
    render(<DataFileBrowser extensions={['.nif']} kind="NIF" onPick={() => {}} onPickSource={onPickSource} />);
    await screen.findByText('1 of 1 NIF files');

    fireEvent.click(screen.getByLabelText('Conflicts only'));
    await waitFor(() => expect(dataFiles.Query).toHaveBeenLastCalledWith(expect.objectContaining({ conflictsOnly: true })));

    fireEvent.click(await screen.findByRole('button', { name: `Sources of ${CONTESTED.path}` }));
    await act(async () => { fireEvent.click(screen.getByRole('button', { name: 'Open copy from ModLow' })); });
    expect(onPickSource).toHaveBeenCalledWith(expect.objectContaining({ path: CONTESTED.path }), CONTESTED.sources[1], false);

    await act(async () => { fireEvent.click(screen.getByRole('button', { name: 'Extract copy from ModLow' })); });
    expect(dataFiles.Extract).toHaveBeenCalledWith(CONTESTED.path, 'loose', CONTESTED.sources[1].path, false);
    expect(screen.getByRole('status').textContent).toContain('C:/Out/meshes/armor/helmet.nif');
  });

  // Regression: unreadable BA2 archives dropped their files from the list without any warning.
  it('warns when archives were skipped and the list is partial', async () => {
    stubContested({ partial: true, skippedArchives: ['Broken - Main.ba2'] });
    render(<DataFileBrowser extensions={['.nif']} kind="NIF" onPick={() => {}} />);
    expect((await screen.findByRole('alert')).textContent).toBe('Skipped 1 unreadable BA2 archive: Broken - Main.ba2');
  });
});

const CONTESTED = {
  path: 'meshes/armor/helmet.nif', provider: 'ModHigh', archive: 'ModHigh - Main.ba2', size: 4,
  sources: [
    { kind: 'archive', label: 'ModHigh', path: 'C:/mods/ModHigh/ModHigh - Main.ba2', winner: true },
    { kind: 'loose', label: 'ModLow', path: 'C:/mods/ModLow/meshes/armor/helmet.nif', winner: false },
  ],
};

function stubContested(extra: object = {}) {
  const dataFiles = {
    Query: vi.fn(async (query: DataFilesQuery) => JSON.stringify({
      generation: 1, entries: 1, noData: false, namelessArchives: [], total: 1, matched: 1, offset: query.offset ?? 0,
      directFiles: 1, folders: [], providers: [], items: [CONTESTED], ...extra,
    })),
    Materialize: vi.fn(),
    Extract: vi.fn(async () => JSON.stringify({ outputPath: 'C:/Out/meshes/armor/helmet.nif' })),
    Status: vi.fn(),
    Refresh: vi.fn(),
  };
  vi.stubGlobal('chrome', { webview: { hostObjects: { dataFiles } } });
  return dataFiles;
}
