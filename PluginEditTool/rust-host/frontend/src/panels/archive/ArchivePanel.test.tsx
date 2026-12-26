import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { ArchiveEntry, ArchiveHost } from '../../core/backend';
import type { ConfirmRequest } from '../../core/useDialogs';
import ArchivePanel from './ArchivePanel';

const dialogs = vi.hoisted(() => ({ confirm: vi.fn<(req: ConfirmRequest) => Promise<boolean>>() }));
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ confirm: dialogs.confirm }) }));

const listing = (entries: ArchiveEntry[], extra: Record<string, unknown> = {}) => JSON.stringify({
  archiveName: 'A.ba2',
  totalCount: entries.length,
  shownCount: entries.length,
  truncated: false,
  entries,
  ...extra,
});

function installHost(overrides: Partial<ArchiveHost> = {}): ArchiveHost {
  const host: ArchiveHost = {
    BrowseForFile: vi.fn(async () => ''),
    BrowseForFolder: vi.fn(async () => ''),
    BrowseForSave: vi.fn(async () => ''),
    List: vi.fn(async () => listing([])),
    ExtractFile: vi.fn(async () => ''),
    ExtractSelected: vi.fn(async () => 'Extracted 1 file'),
    ExtractAll: vi.fn(async () => 'Extracted 2 files'),
    Compare: vi.fn(async () => JSON.stringify({ added: [], removed: [], changed: [], identicalCount: 0 })),
    Pack: vi.fn(async () => 'RESULT: success'),
    OpenFolder: vi.fn(async () => ''),
    ...overrides,
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { archive: host } } } });
  return host;
}

function renderPanel(path = 'Data/A.ba2') {
  localStorage.setItem('archive.archivePath', path);
  render(<ArchivePanel onClose={() => {}} />);
  return {
    pathInput: screen.getByPlaceholderText('Path to a .ba2/.bsa…') as HTMLInputElement,
    filterInput: screen.getByPlaceholderText('Filter (contains)…') as HTMLInputElement,
  };
}

const button = (label: string) => screen.getByText(label).closest('button') as HTMLButtonElement;

afterEach(() => {
  dialogs.confirm.mockReset();
  cleanup();
  localStorage.clear();
  sessionStorage.clear();
  Reflect.deleteProperty(window, 'chrome');
});

describe('ArchivePanel open request', () => {
  const request = { path: 'Data/Mod - Textures.ba2', filter: 'iron_d.dds' };

  it('lists the archive and filter handed over on first render and reports the request handled', async () => {
    const host = installHost({ List: vi.fn(async () => listing([{ path: 'textures/iron_d.dds', size: 64 }])) });
    const handled = vi.fn();
    localStorage.setItem('archive.archivePath', 'Data/Old.ba2');
    render(<ArchivePanel onClose={() => {}} openRequest={request} onOpenRequestHandled={handled} />);
    await screen.findByText('textures/iron_d.dds');
    expect(host.List).toHaveBeenCalledTimes(1);
    expect(host.List).toHaveBeenCalledWith('Data/Mod - Textures.ba2', 'iron_d.dds', 2000, 'simple');
    expect((screen.getByPlaceholderText('Path to a .ba2/.bsa…') as HTMLInputElement).value).toBe('Data/Mod - Textures.ba2');
    expect((screen.getByPlaceholderText('Filter (contains)…') as HTMLInputElement).value).toBe('iron_d.dds');
    expect(handled).toHaveBeenCalledTimes(1);
  });

  it('takes a request that arrives while the panel is already mounted', async () => {
    const host = installHost({ List: vi.fn(async () => listing([{ path: 'textures/iron_d.dds', size: 64 }])) });
    const handled = vi.fn();
    localStorage.setItem('archive.archivePath', 'Data/Old.ba2');
    const { rerender } = render(<ArchivePanel onClose={() => {}} onOpenRequestHandled={handled} />);
    expect(host.List).not.toHaveBeenCalled();
    rerender(<ArchivePanel onClose={() => {}} openRequest={request} onOpenRequestHandled={handled} />);
    await screen.findByText('textures/iron_d.dds');
    expect(host.List).toHaveBeenCalledTimes(1);
    expect(host.List).toHaveBeenCalledWith('Data/Mod - Textures.ba2', 'iron_d.dds', 2000, 'simple');
    expect((screen.getByPlaceholderText('Path to a .ba2/.bsa…') as HTMLInputElement).value).toBe('Data/Mod - Textures.ba2');
    expect((screen.getByPlaceholderText('Filter (contains)…') as HTMLInputElement).value).toBe('iron_d.dds');
    expect(handled).toHaveBeenCalledTimes(1);
  });

  it('takes a second request after the first was handled', async () => {
    const host = installHost({ List: vi.fn(async () => listing([{ path: 'textures/a.dds', size: 64 }])) });
    const { rerender } = render(<ArchivePanel onClose={() => {}} openRequest={request} />);
    await screen.findByText('textures/a.dds');
    rerender(<ArchivePanel onClose={() => {}} openRequest={null} />);
    rerender(<ArchivePanel onClose={() => {}} openRequest={{ path: 'Data/Other.ba2', filter: 'b.dds' }} />);
    await waitFor(() => expect(host.List).toHaveBeenCalledTimes(2));
    expect(host.List).toHaveBeenLastCalledWith('Data/Other.ba2', 'b.dds', 2000, 'simple');
  });

  it('does not list anything when no request is given', () => {
    const host = installHost();
    renderPanel('Data/Old.ba2');
    expect(host.List).not.toHaveBeenCalled();
  });
});

describe('ArchivePanel listing', () => {
  it('renders the listed entries with their counts and enables extraction once a row is selected', async () => {
    const host = installHost({
      List: vi.fn(async () => listing(
        [{ path: 'meshes/a.nif', size: 2048 }, { path: 'textures/b.dds', size: 4096 }],
        { totalCount: 5, shownCount: 2, truncated: true },
      )),
    });
    renderPanel();

    fireEvent.click(screen.getByRole('button', { name: 'List' }));

    await screen.findByText('meshes/a.nif');
    expect(screen.getByText('textures/b.dds')).toBeTruthy();
    expect(screen.getByText(/2 of 5 entries shown/)).toBeTruthy();
    expect(screen.getByText(/narrow with a filter/)).toBeTruthy();
    expect(screen.getByText('4,096 B')).toBeTruthy();
    expect(host.List).toHaveBeenCalledWith('Data/A.ba2', '', 2000, 'simple');
    expect(button('Extract All').disabled).toBe(false);
    expect(button('Extract Selected (0)').disabled).toBe(true);

    const rowCheckbox = screen.getByText('meshes/a.nif').closest('tr')!.querySelector('input')!;
    fireEvent.click(rowCheckbox);
    await waitFor(() => expect(button('Extract Selected (1)').disabled).toBe(false));
  });
});

describe('ArchivePanel archive path changes', () => {
  it('clears the list, extraction banner and folder link when the path is edited', async () => {
    const host = installHost({
      List: vi.fn(async () => listing([{ path: 'meshes/a.nif', size: 10 }])),
      BrowseForFolder: vi.fn(async () => 'D:/out'),
      ExtractAll: vi.fn(async () => 'Extracted 2 files'),
    });
    const { pathInput } = renderPanel();

    fireEvent.click(screen.getByRole('button', { name: 'List' }));
    await screen.findByText('meshes/a.nif');
    fireEvent.click(screen.getByText(/^Extract All/));
    await screen.findByText('Extracted 2 files');
    expect(host.ExtractAll).toHaveBeenCalledWith('Data/A.ba2', 'D:/out', '', 0, 'simple', false);
    expect(screen.getByText('Open folder')).toBeTruthy();

    fireEvent.change(pathInput, { target: { value: 'Data/B.ba2' } });

    expect(screen.queryByText('meshes/a.nif')).toBeNull();
    expect(screen.queryByText('Extracted 2 files')).toBeNull();
    expect(screen.queryByText('Open folder')).toBeNull();
    expect(screen.queryByText(/entr(y|ies) shown/)).toBeNull();
    expect(screen.getByText('Pick a .ba2/.bsa, then List.')).toBeTruthy();
  });

  it('discards a List response that arrives for the path the user already left', async () => {
    let resolveList: (value: string) => void = () => {};
    installHost({ List: vi.fn(() => new Promise<string>(resolve => { resolveList = resolve; })) });
    const { pathInput } = renderPanel();

    fireEvent.click(screen.getByRole('button', { name: 'List' }));
    expect(button('Loading…').disabled).toBe(true);

    fireEvent.change(pathInput, { target: { value: 'Data/B.ba2' } });
    await act(async () => { resolveList(listing([{ path: 'meshes/stale.nif', size: 1 }])); });

    expect(screen.queryByText('meshes/stale.nif')).toBeNull();
    expect(screen.queryByText(/entr(y|ies) shown/)).toBeNull();
    await waitFor(() => expect(button('List').disabled).toBe(false));
    expect(screen.getByText('Pick a .ba2/.bsa, then List.')).toBeTruthy();
  });
});

describe('ArchivePanel out-of-order List responses', () => {
  it('keeps the newer list when an older slower List resolves after it', async () => {
    let resolveSlow: (value: string) => void = () => {};
    const host = installHost({
      List: vi.fn((_path: string, filter: string) => (filter === ''
        ? new Promise<string>(resolve => { resolveSlow = resolve; })
        : Promise.resolve(listing([{ path: 'meshes/new.nif', size: 2 }])))),
    });
    const { filterInput } = renderPanel();

    fireEvent.click(screen.getByRole('button', { name: 'List' }));
    fireEvent.change(filterInput, { target: { value: 'nif' } });
    fireEvent.keyDown(filterInput, { key: 'Enter' });

    await screen.findByText('meshes/new.nif');
    expect(host.List).toHaveBeenLastCalledWith('Data/A.ba2', 'nif', 2000, 'simple');

    await act(async () => { resolveSlow(listing([{ path: 'meshes/old.nif', size: 3 }])); });

    expect(screen.queryByText('meshes/old.nif')).toBeNull();
    expect(screen.getByText('meshes/new.nif')).toBeTruthy();
    expect(button('List').disabled).toBe(false);
  });

  it('ignores an older List resolving while a newer one is still in flight and stays busy', async () => {
    const pending: Array<(value: string) => void> = [];
    const host = installHost({ List: vi.fn(() => new Promise<string>(resolve => { pending.push(resolve); })) });
    const { filterInput } = renderPanel();

    fireEvent.click(screen.getByRole('button', { name: 'List' }));
    fireEvent.change(filterInput, { target: { value: 'nif' } });
    fireEvent.keyDown(filterInput, { key: 'Enter' });
    expect(host.List).toHaveBeenCalledTimes(2);

    await act(async () => { pending[0](listing([{ path: 'meshes/old.nif', size: 3 }])); });
    expect(screen.queryByText('meshes/old.nif')).toBeNull();
    expect(screen.getByText('Loading…')).toBeTruthy();

    await act(async () => { pending[1](listing([{ path: 'meshes/new.nif', size: 2 }])); });
    await screen.findByText('meshes/new.nif');
    expect(button('List').disabled).toBe(false);
  });

  it('ignores an older List rejection after a path edit and clears busy', async () => {
    let rejectSlow: (reason: unknown) => void = () => {};
    installHost({ List: vi.fn(() => new Promise<string>((_resolve, reject) => { rejectSlow = reject; })) });
    const { pathInput } = renderPanel();

    fireEvent.click(screen.getByRole('button', { name: 'List' }));
    fireEvent.change(pathInput, { target: { value: 'Data/B.ba2' } });
    await act(async () => { rejectSlow(new Error('disk offline')); });

    expect(screen.queryByText(/Could not read archive/)).toBeNull();
    expect(button('List').disabled).toBe(false);
  });
});

describe('ArchivePanel stale filter extraction', () => {
  it('shows a visible warning and refuses Extract All when filter changes after listing', async () => {
    const host = installHost({
      List: vi.fn(async () => listing([{ path: 'meshes/a.nif', size: 10 }])),
      BrowseForFolder: vi.fn(async () => 'D:/out'),
      ExtractAll: vi.fn(async () => 'Extracted 1 file'),
    });
    const { filterInput } = renderPanel();

    fireEvent.click(screen.getByRole('button', { name: 'List' }));
    await screen.findByText('meshes/a.nif');
    fireEvent.click(screen.getByText(/^Extract All/));
    await screen.findByText('Extracted 1 file');

    fireEvent.change(filterInput, { target: { value: 'dds' } });
    fireEvent.click(screen.getByText(/^Extract All/));

    expect(host.ExtractAll).toHaveBeenCalledTimes(1);
    expect(screen.getByText('The archive or filter changed after this list was loaded. List again before extracting.')).toBeTruthy();
    expect(screen.queryByText('Open folder')).toBeNull();
  });

  it('guards Extract Selected on stale filter, clears lastOutDir on non-Extracted result, and ignores Enter mid-extraction', async () => {
    let finishExtract: (value: string) => void = () => {};
    const host = installHost({
      List: vi.fn(async () => listing([{ path: 'meshes/a.nif', size: 10 }])),
      BrowseForFolder: vi.fn(async () => 'D:/out'),
      ExtractSelected: vi.fn(async () => 'Nothing matching selection'),
      ExtractAll: vi.fn(() => new Promise<string>(resolve => { finishExtract = resolve; })),
    });
    const { filterInput } = renderPanel();

    fireEvent.click(screen.getByRole('button', { name: 'List' }));
    await screen.findByText('meshes/a.nif');
    const rowCheckbox = screen.getByText('meshes/a.nif').closest('tr')!.querySelector('input')!;
    fireEvent.click(rowCheckbox);
    fireEvent.click(button('Extract Selected (1)'));
    await screen.findByText('Nothing matching selection');
    expect(host.ExtractSelected).toHaveBeenCalledWith('Data/A.ba2', JSON.stringify(['meshes/a.nif']), 'D:/out', false);
    expect(screen.queryByText('Open folder')).toBeNull();

    fireEvent.change(filterInput, { target: { value: 'dds' } });
    fireEvent.click(button('Extract Selected (1)'));
    expect(host.ExtractSelected).toHaveBeenCalledTimes(1);
    expect(screen.getByText('The archive or filter changed after this list was loaded. List again before extracting.')).toBeTruthy();

    fireEvent.change(filterInput, { target: { value: '' } });
    fireEvent.click(screen.getByText(/^Extract All/));
    await waitFor(() => expect(host.ExtractAll).toHaveBeenCalledTimes(1));

    fireEvent.keyDown(filterInput, { key: 'Enter' });
    expect(host.List).toHaveBeenCalledTimes(1);

    await act(async () => { finishExtract('Extracted 42 files'); });
    await screen.findByText('Extracted 42 files');
    expect(screen.getByText('Open folder')).toBeTruthy();
    expect(button('List').disabled).toBe(false);
  });
});

describe('ArchivePanel extraction in flight', () => {
  it('reports the Extract Selected result when the path is edited while files are still being written', async () => {
    let finishExtract: (value: string) => void = () => {};
    const host = installHost({
      List: vi.fn(async () => listing([{ path: 'meshes/a.nif', size: 10 }])),
      BrowseForFolder: vi.fn(async () => 'D:/out'),
      ExtractSelected: vi.fn(() => new Promise<string>(resolve => { finishExtract = resolve; })),
    });
    const { pathInput } = renderPanel();

    fireEvent.click(screen.getByRole('button', { name: 'List' }));
    await screen.findByText('meshes/a.nif');
    fireEvent.click(screen.getByText('meshes/a.nif').closest('tr')!.querySelector('input')!);
    fireEvent.click(button('Extract Selected (1)'));

    await waitFor(() => expect(host.ExtractSelected).toHaveBeenCalledTimes(1));
    expect(host.ExtractSelected).toHaveBeenCalledWith('Data/A.ba2', JSON.stringify(['meshes/a.nif']), 'D:/out', false);
    expect(button('Extract All').disabled).toBe(true);
    expect(button('Loading…').disabled).toBe(true);
    fireEvent.click(button('Extract All'));
    fireEvent.click(button('Loading…'));
    expect(host.ExtractAll).toHaveBeenCalledTimes(0);
    expect(host.List).toHaveBeenCalledTimes(1);

    fireEvent.change(pathInput, { target: { value: 'Data/B.ba2' } });
    expect(screen.queryByText('meshes/a.nif')).toBeNull();

    await act(async () => { finishExtract('Extracted 1 file'); });
    await screen.findByText('Extracted 1 file');
    expect(screen.getByText('Open folder')).toBeTruthy();
    await waitFor(() => expect(button('List').disabled).toBe(false));
  });

  it('drops the folder link from an earlier extraction when the next Extract Selected fails', async () => {
    const host = installHost({
      List: vi.fn(async () => listing([{ path: 'meshes/a.nif', size: 10 }])),
      BrowseForFolder: vi.fn(async () => 'D:/out'),
      ExtractSelected: vi.fn()
        .mockResolvedValueOnce('Extracted 1 file')
        .mockRejectedValueOnce(new Error('disk full')),
    });
    renderPanel();

    fireEvent.click(screen.getByRole('button', { name: 'List' }));
    await screen.findByText('meshes/a.nif');
    fireEvent.click(screen.getByText('meshes/a.nif').closest('tr')!.querySelector('input')!);
    fireEvent.click(button('Extract Selected (1)'));

    await screen.findByText('Extracted 1 file');
    expect(screen.getByText('Open folder')).toBeTruthy();
    expect(host.ExtractSelected).toHaveBeenCalledTimes(1);

    fireEvent.click(button('Extract Selected (1)'));

    await screen.findByText('Error: disk full');
    expect(screen.queryByText('Extracted 1 file')).toBeNull();
    expect(screen.queryByText('Open folder')).toBeNull();
    await waitFor(() => expect(button('List').disabled).toBe(false));
  });
});

describe('ArchivePanel compare staleness', () => {
  it('flags a comparison that resolved for paths the inputs have since left', async () => {
    let resolveCompare: (value: string) => void = () => {};
    const host = installHost({ Compare: vi.fn(() => new Promise<string>(resolve => { resolveCompare = resolve; })) });
    renderPanel();

    fireEvent.click(screen.getByText('Compare with another archive'));
    const bInput = screen.getByPlaceholderText('Path to the archive to compare against…');
    fireEvent.change(bInput, { target: { value: 'Data/B.ba2' } });
    fireEvent.click(screen.getByText('Compare'));
    expect(host.Compare).toHaveBeenCalledWith('Data/A.ba2', 'Data/B.ba2');

    fireEvent.change(bInput, { target: { value: 'Data/C.ba2' } });
    await act(async () => {
      resolveCompare(JSON.stringify({ added: ['meshes/x.nif'], removed: [], changed: [], identicalCount: 3 }));
    });

    expect(screen.getByText('+1 added')).toBeTruthy();
    expect(screen.getByText('3 identical')).toBeTruthy();
    expect(screen.getByText('These results were produced for different paths. Compare again to refresh.')).toBeTruthy();
    expect(button('Compare').disabled).toBe(false);
  });

  it('releases the compare busy state when the comparison fails', async () => {
    let rejectCompare: (reason: unknown) => void = () => {};
    installHost({ Compare: vi.fn(() => new Promise<string>((_resolve, reject) => { rejectCompare = reject; })) });
    renderPanel();

    fireEvent.click(screen.getByText('Compare with another archive'));
    fireEvent.change(screen.getByPlaceholderText('Path to the archive to compare against…'), { target: { value: 'Data/B.ba2' } });
    fireEvent.click(screen.getByText('Compare'));
    expect(screen.getByText('Comparing…')).toBeTruthy();

    await act(async () => { rejectCompare(new Error('compare offline')); });

    await screen.findByText('Could not compare: compare offline');
    expect(button('Compare').disabled).toBe(false);
  });
});

it.each(['return', 'reject'])('shows folder-open errors from %s', async mode => {
  installHost({
    List: vi.fn(async () => listing([{ path: 'meshes/a.nif', size: 10 }])),
    BrowseForFolder: vi.fn(async () => 'D:/out'),
    OpenFolder: vi.fn(async () => { if (mode === 'reject') throw new Error('folder unavailable'); return 'folder unavailable'; }),
  });
  renderPanel();
  fireEvent.click(screen.getByRole('button', { name: 'List' }));
  await screen.findByText('meshes/a.nif');
  fireEvent.click(screen.getByText(/^Extract All/));
  fireEvent.click(await screen.findByText('Open folder'));
  expect(await screen.findByText(/folder unavailable/)).toBeTruthy();
});

describe('ArchivePanel pack overwrite', () => {
  const openPack = () => {
    localStorage.setItem('archive.packSources', JSON.stringify(['D:/mod/Meshes']));
    localStorage.setItem('archive.packOutput', 'D:/out/My Mod - Main.ba2');
    localStorage.setItem('archive.packRoot', 'D:/mod');
    renderPanel();
    fireEvent.click(screen.getByText('Pack folder(s) into a new BA2'));
  };
  const defaultOptions = JSON.stringify({ shareData: true, splitMb: 0, compression: 'perType' });
  const packArgs = (overwrite: boolean) =>
    [JSON.stringify(['D:/mod/Meshes']), 'D:/out/My Mod - Main.ba2', 'General', 'D:/mod', true, false, overwrite, defaultOptions];

  // Detects: Pack must ask before replacing an existing BA2 and must resend with overwrite only after the user agrees.
  it('asks before replacing an existing archive and resends with overwrite only after the user confirms', async () => {
    dialogs.confirm.mockResolvedValue(true);
    const host = installHost({
      Pack: vi.fn()
        .mockResolvedValueOnce('EXISTS: Output archive already exists: D:/out/My Mod - Main.ba2. Pass overwrite=true to replace it')
        .mockResolvedValueOnce('RESULT: success (output -> D:/out/My Mod - Main.ba2)'),
    });
    openPack();

    fireEvent.click(button('Pack'));

    await screen.findByText('RESULT: success (output -> D:/out/My Mod - Main.ba2)');
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
    expect(dialogs.confirm.mock.calls[0][0].message).toContain('D:/out/My Mod - Main.ba2');
    expect(host.Pack).toHaveBeenNthCalledWith(1, ...packArgs(false));
    expect(host.Pack).toHaveBeenNthCalledWith(2, ...packArgs(true));
  });

  // Detects: a declined overwrite prompt must not resend Pack and must leave the panel usable.
  it('leaves the existing archive alone when the user declines the overwrite', async () => {
    dialogs.confirm.mockResolvedValue(false);
    const host = installHost({ Pack: vi.fn(async () => 'EXISTS: Output archive already exists: D:/out/My Mod - Main.ba2') });
    openPack();

    fireEvent.click(button('Pack'));

    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    await waitFor(() => expect(button('Pack').disabled).toBe(false));
    expect(host.Pack).toHaveBeenCalledTimes(1);
    expect(host.Pack).toHaveBeenCalledWith(...packArgs(false));
    expect(screen.queryByText(/EXISTS:/)).toBeNull();
  });

  // Detects: refusals other than "output exists" must show their error and must not offer an overwrite.
  it('shows other Pack refusals without offering an overwrite', async () => {
    const host = installHost({
      Pack: vi.fn(async () => 'Error: Refusing to write an official Fallout 4 archive name: Fallout4 - Main.ba2'),
    });
    openPack();

    fireEvent.click(button('Pack'));

    await screen.findByText(/official Fallout 4 archive name/);
    expect(dialogs.confirm).not.toHaveBeenCalled();
    expect(host.Pack).toHaveBeenCalledTimes(1);
  });
});

describe('ArchivePanel pack options', () => {
  const openPack = () => {
    localStorage.setItem('archive.packSources', JSON.stringify(['D:/mod/Meshes']));
    localStorage.setItem('archive.packOutput', 'D:/out/My Mod - Main.ba2');
    localStorage.setItem('archive.packRoot', 'D:/mod');
    renderPanel();
    fireEvent.click(screen.getByText('Pack folder(s) into a new BA2'));
  };

  // Detects: shared data, the split size and the compression mode must reach the host, and a successful native pack must read as success.
  it('sends the chosen shared data, split size and compression mode and shows the naming caveat', async () => {
    const host = installHost({ Pack: vi.fn(async () => 'Packed 2 file(s) into D:/out/My Mod - Main.ba2 (10 bytes, native Radicle BA2).') });
    openPack();
    expect(screen.queryByText(/sResourceArchive2List/)).toBeNull();

    fireEvent.click(screen.getByLabelText(/Shared data/));
    fireEvent.change(screen.getByLabelText('Compression'), { target: { value: 'none' } });
    fireEvent.change(screen.getByLabelText('Split archive'), { target: { value: '4096' } });
    expect(screen.getByText(/sResourceArchive2List/)).toBeTruthy();
    expect(screen.getByText(/not confirmed in the game itself/)).toBeTruthy();
    fireEvent.click(button('Pack'));

    const banner = await screen.findByText(/^Packed 2 file\(s\)/);
    expect(banner.closest('.papyrus-banner')!.className).toContain('ok');
    expect(host.Pack).toHaveBeenCalledWith(
      JSON.stringify(['D:/mod/Meshes']), 'D:/out/My Mod - Main.ba2', 'General', 'D:/mod', false, false, false,
      JSON.stringify({ shareData: false, splitMb: 4096, compression: 'none' }),
    );
  });

  // Detects: each pack choice must explain itself on hover, since the labels alone do not say what shared data or the by-type mode does.
  it('explains the three pack choices', () => {
    installHost();
    openPack();
    expect(screen.getByLabelText(/Shared data/).closest('label')!.getAttribute('title')).toMatch(/share one stored copy/);
    expect(screen.getByLabelText('Compression').getAttribute('title')).toMatch(/Sound, music and string/);
    expect(screen.getByLabelText('Split archive').getAttribute('title')).toMatch(/numbered archive/);
  });

  // Detects: the chosen options must survive closing and reopening the panel.
  it('remembers the options between sessions', () => {
    localStorage.setItem('archive.pack.shareData', '0');
    localStorage.setItem('archive.pack.splitMb', '2048');
    localStorage.setItem('archive.pack.compression', 'all');
    installHost();
    openPack();
    expect((screen.getByLabelText(/Shared data/) as HTMLInputElement).checked).toBe(false);
    expect((screen.getByLabelText('Split archive') as HTMLSelectElement).value).toBe('2048');
    expect((screen.getByLabelText('Compression') as HTMLSelectElement).value).toBe('all');
  });
});

describe('ArchivePanel info, identical files and edit', () => {
  // Detects: the info view must show header, version, type and counts, and say there are no flags.
  it('shows archive info with no flags', async () => {
    const host = installHost({
      Info: vi.fn(async () => JSON.stringify({
        type: 'GNRL', typeLabel: 'General (GNRL)', version: 1, hasNameTable: true, flags: [], fileSize: 1234,
        entryCount: 3, chunkCount: 3, compressedChunks: 2, storedChunks: 1, sharedChunks: 1, sharedBytes: 99,
        packedBytes: 500, unpackedBytes: 900,
      })),
    });
    renderPanel();
    fireEvent.click(screen.getByText('Archive info'));
    fireEvent.click(button('Show info'));

    await screen.findByText('General (GNRL)');
    expect(host.Info).toHaveBeenCalledWith('Data/A.ba2');
    expect(screen.getByText('no flags')).toBeTruthy();
    expect(screen.getByText(/3 \(2 compressed, 1 stored\)/)).toBeTruthy();
    expect(screen.getByText(/1 chunk\(s\), 99 B not repeated/)).toBeTruthy();
  });

  it('reports an info failure and a host without info', async () => {
    installHost({ Info: vi.fn(async () => JSON.stringify({ error: 'bad header' })) });
    renderPanel();
    fireEvent.click(screen.getByText('Archive info'));
    fireEvent.click(button('Show info'));
    expect(await screen.findByText(/Could not read archive info: bad header/)).toBeTruthy();
    cleanup();
    localStorage.clear();

    installHost();
    renderPanel();
    fireEvent.click(screen.getByText('Archive info'));
    expect(screen.getByText(/no archive info/)).toBeTruthy();
    expect(button('Show info').disabled).toBe(true);
  });

  // Detects: identical files must be grouped with their paths and the repeated byte total.
  it('lists groups of identical files', async () => {
    const host = installHost({
      FindIdentical: vi.fn(async () => JSON.stringify({
        groupCount: 1, duplicateFiles: 2, wastedBytes: 2048,
        groups: [{ size: 2048, count: 2, paths: ['meshes/a.nif', 'meshes/b.nif'] }],
      })),
    });
    renderPanel();
    fireEvent.click(screen.getByText('Find identical files'));
    fireEvent.click(button('Find identical'));

    await screen.findByText('meshes/b.nif');
    expect(host.FindIdentical).toHaveBeenCalledWith('Data/A.ba2');
    expect(screen.getByText('meshes/a.nif')).toBeTruthy();
    expect(screen.getByText(/2,048 B repeated/)).toBeTruthy();
  });

  // Detects: replace, add and remove edits must reach Edit together and ask before overwriting the source archive.
  it('applies replace, add and remove edits and asks before overwriting', async () => {
    dialogs.confirm.mockResolvedValue(true);
    const host = installHost({
      List: vi.fn(async () => listing([{ path: 'meshes/a.nif', size: 10 }, { path: 'meshes/b.nif', size: 10 }])),
      BrowseForFile: vi.fn(async () => 'D:/new/gun.nif'),
      Edit: vi.fn()
        .mockResolvedValueOnce('EXISTS: Output archive already exists: Data/A.ba2')
        .mockResolvedValueOnce('Packed 3 file(s) into Data/A.ba2 (100 bytes, native Radicle BA2).'),
    });
    renderPanel();
    fireEvent.click(screen.getByRole('button', { name: 'List' }));
    await screen.findByText('meshes/a.nif');
    fireEvent.click(screen.getByText('meshes/b.nif').closest('tr')!.querySelector('input')!);

    fireEvent.click(screen.getByText('Edit archive (replace, add or remove files)'));
    fireEvent.change(screen.getByPlaceholderText(/In-archive path/), { target: { value: 'Meshes\\Gun.nif' } });
    fireEvent.click(screen.getAllByText('Browse…').at(-1)!);
    await waitFor(() => expect((screen.getByPlaceholderText('File on disk…') as HTMLInputElement).value).toBe('D:/new/gun.nif'));
    fireEvent.click(button('Replace / add'));
    fireEvent.click(button('Remove selected (1)'));
    expect(screen.getByText(/Meshes\\Gun.nif <- D:\/new\/gun.nif/)).toBeTruthy();
    fireEvent.click(button('Apply edits'));

    await screen.findByText(/^Packed 3 file\(s\)/);
    const edits = JSON.stringify([
      { relativePath: 'Meshes\\Gun.nif', sourcePath: 'D:/new/gun.nif' },
      { relativePath: 'meshes/b.nif', remove: true },
    ]);
    const options = JSON.stringify({ shareData: true, splitMb: 0, compression: 'perType' });
    expect(host.Edit).toHaveBeenNthCalledWith(1, 'Data/A.ba2', edits, 'Data/A.ba2', options, false, false);
    expect(host.Edit).toHaveBeenNthCalledWith(2, 'Data/A.ba2', edits, 'Data/A.ba2', options, false, true);
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
  });

  it('drops queued edits when the archive path changes', async () => {
    const host = installHost({
      List: vi.fn(async () => listing([{ path: 'meshes/a.nif', size: 10 }])),
      Edit: vi.fn(async () => 'Packed 1 file(s) into Data/B.ba2 (100 bytes, native Radicle BA2).'),
    });
    const { pathInput } = renderPanel();
    fireEvent.click(screen.getByRole('button', { name: 'List' }));
    fireEvent.click((await screen.findByText('meshes/a.nif')).closest('tr')!.querySelector('input')!);
    fireEvent.click(screen.getByText('Edit archive (replace, add or remove files)'));
    fireEvent.click(button('Remove selected (1)'));
    expect(screen.getByText('meshes/a.nif', { selector: '.archive-compare-path' })).toBeTruthy();
    expect(button('Apply edits').disabled).toBe(false);

    fireEvent.change(pathInput, { target: { value: 'Data/B.ba2' } });

    expect(screen.queryByText('meshes/a.nif', { selector: '.archive-compare-path' })).toBeNull();
    expect(button('Apply edits').disabled).toBe(true);
    expect(host.Edit).not.toHaveBeenCalled();
  });
});

const listThen = async (entries: ArchiveEntry[]) => {
  fireEvent.click(screen.getByRole('button', { name: 'List' }));
  await screen.findByText(entries[0].path);
};

describe('ArchivePanel entry preview', () => {
  const entries = [{ path: 'Interface/notes.txt', size: 5 }, { path: 'Textures/a.dds', size: 90 }, { path: 'Meshes/a.nif', size: 9 }];

  // Detects: a text entry must render its text and a DDS its image, each requested for the clicked entry only.
  it('shows text, image and no-preview results for the clicked entry', async () => {
    const host = installHost({
      List: vi.fn(async () => listing(entries)),
      Preview: vi.fn(async (_archive: string, inner: string) => JSON.stringify(
        inner.endsWith('.txt') ? { kind: 'text', text: 'Hello there', truncated: true, bytes: 70000 }
          : inner.endsWith('.dds') ? { kind: 'image', dataUrl: 'data:image/png;base64,AAAA' }
            : { kind: 'none', reason: 'No preview for .nif files' })),
    });
    renderPanel();
    await listThen(entries);

    fireEvent.click(screen.getByText('Interface/notes.txt'));
    await screen.findByText('Hello there');
    expect(screen.getByText(/Showing the first 64 KiB of 70,000 bytes/)).toBeTruthy();
    expect(host.Preview).toHaveBeenCalledWith('Data/A.ba2', 'Interface/notes.txt');

    fireEvent.click(screen.getByText('Textures/a.dds'));
    const image = await screen.findByAltText('Preview of Textures/a.dds') as HTMLImageElement;
    expect(image.src).toBe('data:image/png;base64,AAAA');

    fireEvent.click(screen.getByText('Meshes/a.nif'));
    await screen.findByText('No preview for .nif files');
  });

  // Detects: a failed or stale preview must show an error instead of leaving the previous entry's content on screen.
  it('reports a failed preview and drops the preview when the path is edited', async () => {
    installHost({
      List: vi.fn(async () => listing(entries)),
      Preview: vi.fn(async () => JSON.stringify({ error: 'Error: archive entry not found' })),
    });
    const { pathInput } = renderPanel();
    await listThen(entries);

    fireEvent.click(screen.getByText('Textures/a.dds'));
    await screen.findByText('Could not preview: archive entry not found');

    fireEvent.change(pathInput, { target: { value: 'Data/B.ba2' } });
    expect(screen.queryByLabelText('Entry preview')).toBeNull();
  });
});

describe('ArchivePanel save as version', () => {
  const entries = [{ path: 'a.txt', size: 1 }];
  const reply = (extra: Record<string, unknown> = {}) => JSON.stringify({
    output: 'D:/out/new.ba2', type: 'General', fromVersion: 1, version: 8, entries: 1, bytes: 100,
    diagnostics: [{ code: 'BA2_NON_V1_VERSION', entryPath: '', message: 'pre-NG installs cannot read v8', isError: false }], ...extra,
  });
  const open = async (host: ArchiveHost) => {
    renderPanel();
    await listThen(entries);
    fireEvent.click(screen.getByText('Save as version…'));
    return host;
  };

  // Detects: the rewrite must target the listed archive with the chosen version and show the validation diagnostics.
  it('asks for a destination, sends the chosen version and lists the diagnostics', async () => {
    const host = await open(installHost({
      List: vi.fn(async () => listing(entries)),
      BrowseForSave: vi.fn(async () => 'D:/out/new.ba2'),
      RewriteVersion: vi.fn(async () => reply()),
    }));
    fireEvent.change(screen.getByLabelText('Target archive version'), { target: { value: '8' } });
    fireEvent.click(button('Save as…'));

    await screen.findByText(/Wrote 1 General entry as version 8 \(was 1\) to D:\/out\/new.ba2/);
    expect(host.RewriteVersion).toHaveBeenCalledWith('Data/A.ba2', 'D:/out/new.ba2', 8, false);
    expect(screen.getByLabelText('Validation diagnostics').textContent).toContain('BA2_NON_V1_VERSION');
  });

  // Detects: an existing output must prompt, and only a confirmed prompt may resend with overwrite.
  it('confirms before overwriting and shows refusals without writing', async () => {
    dialogs.confirm.mockResolvedValue(true);
    const host = await open(installHost({
      List: vi.fn(async () => listing(entries)),
      BrowseForSave: vi.fn(async () => 'D:/out/new.ba2'),
      RewriteVersion: vi.fn()
        .mockResolvedValueOnce(JSON.stringify({ error: 'Output archive already exists', exists: true }))
        .mockResolvedValueOnce(reply({ diagnostics: [] }))
        .mockResolvedValueOnce(JSON.stringify({ error: 'Error: Refusing to rewrite an archive in place' })),
    }));
    fireEvent.click(button('Save as…'));
    await screen.findByText(/Wrote 1 General entry/);
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
    expect(host.RewriteVersion).toHaveBeenNthCalledWith(2, 'Data/A.ba2', 'D:/out/new.ba2', 1, true);

    fireEvent.click(button('Save as…'));
    await screen.findByText('Refusing to rewrite an archive in place');
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
  });

  // Detects: cancelling the save dialog must not call the rewrite.
  it('does nothing when the save dialog is cancelled', async () => {
    const host = await open(installHost({
      List: vi.fn(async () => listing(entries)),
      BrowseForSave: vi.fn(async () => ''),
      RewriteVersion: vi.fn(async () => reply()),
    }));
    fireEvent.click(button('Save as…'));
    await waitFor(() => expect(host.BrowseForSave).toHaveBeenCalledTimes(1));
    expect(host.RewriteVersion).not.toHaveBeenCalled();
  });
});
