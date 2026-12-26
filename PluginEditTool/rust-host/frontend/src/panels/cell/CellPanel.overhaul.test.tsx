import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import CellPanel from './CellPanel';
import type { CellListQuery } from '../../core/backend';

const listCells = vi.hoisted(() => vi.fn());
const getPlacedReferences = vi.hoisted(() => vi.fn());

const cellMock = vi.hoisted(() => ({
  GetPlugins: async () => '["Fallout4.esm","DLCCoast.esm"]',
  ListCells: listCells,
  SearchCells: async () => '[]',
  SearchWorldspaces: async () => '[]',
  GetPlacedReferences: getPlacedReferences,
  ResolveWorldspace: async () => '{"worldspaceFormKey":"00003C:Fallout4.esm"}',
  GetCellProperties: async () => '{"values":{},"descriptors":[]}',
  GetCellLand: async () => { throw new Error('CellLandMissing'); },
}));

vi.mock('../../core/backend', () => ({ getCell: () => cellMock, getBackend: () => ({}) }));
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ pickPlugin: vi.fn() }) }));
vi.mock('./viewport/CellViewport', () => ({ default: () => null }));

beforeEach(() => {
  localStorage.clear();
  listCells.mockReset();
  getPlacedReferences.mockReset();
  listCells.mockImplementation(async (query: CellListQuery) => {
    const offset = query.offset ?? 0;
    const allItems = [
      {
        formKey: '0000DD47:Fallout4.esm',
        editorId: 'SanctuaryExt',
        name: 'Sanctuary',
        plugin: 'Fallout4.esm',
        interior: false,
        persistent: false,
        worldspaceFormKey: '00003C:Fallout4.esm',
        worldspaceEditorId: 'Commonwealth',
        worldspaceName: 'Commonwealth',
        gridX: -21,
        gridY: 19,
      },
      {
        formKey: '00000F94:Fallout4.esm',
        editorId: 'Vault111Cryo',
        name: 'Vault 111',
        plugin: 'Fallout4.esm',
        interior: true,
        persistent: false,
        worldspaceFormKey: null,
        worldspaceEditorId: '',
        worldspaceName: '',
        gridX: null,
        gridY: null,
      },
    ];
    const page2 = [
      {
        formKey: '01001234:DLCCoast.esm',
        editorId: 'FarHarborExt01',
        name: 'Far Harbor',
        plugin: 'DLCCoast.esm',
        interior: false,
        persistent: false,
        worldspaceFormKey: '01000B0F:DLCCoast.esm',
        worldspaceEditorId: 'DLC03FarHarbor',
        worldspaceName: 'The Island',
        gridX: 4,
        gridY: -6,
      },
    ];
      const items = offset > 0 ? page2 : allItems;
    const allGroups = [
      { name: 'Vault 111', locationFormKey: '00022222:Fallout4.esm', worldspaceFormKey: null, interior: true, cellCount: 1 },
      { name: 'Gunners Plaza', locationFormKey: '00011111:Fallout4.esm', worldspaceFormKey: '00003C:Fallout4.esm', interior: false, cellCount: 2 },
      { name: 'Sanctuary', locationFormKey: '00033333:Fallout4.esm', worldspaceFormKey: '00003C:Fallout4.esm', interior: false, cellCount: 1 },
    ];
    if (query.parentGroup === 'Gunners Plaza') {
      return JSON.stringify({
        total: 63146,
        totalInteriors: 1419,
        totalExteriors: 61727,
        filtered: 2,
        offset,
        limit: 250,
        returned: 2,
        worldspaces: [],
        groups: allGroups,
        plugins: ['Fallout4.esm'],
        items: [
          {
            formKey: '0000A101:Fallout4.esm',
            editorId: 'GunnersPlazaExt',
            name: 'Gunners Plaza',
            plugin: 'Fallout4.esm',
            interior: false,
            persistent: false,
            worldspaceFormKey: '00003C:Fallout4.esm',
            worldspaceEditorId: 'Commonwealth',
            worldspaceName: 'Commonwealth',
            parentGroup: 'Gunners Plaza',
            gridX: -8,
            gridY: -19,
          },
          {
            formKey: '0000A102:Fallout4.esm',
            editorId: 'GunnersPlazaExt02',
            name: 'Gunners Plaza',
            plugin: 'Fallout4.esm',
            interior: false,
            persistent: false,
            worldspaceFormKey: '00003C:Fallout4.esm',
            worldspaceEditorId: 'Commonwealth',
            worldspaceName: 'Commonwealth',
            parentGroup: 'Gunners Plaza',
            gridX: -7,
            gridY: -19,
          },
        ],
      });
    }
    return JSON.stringify({
      total: 63146,
      totalInteriors: 1419,
      totalExteriors: 61727,
      filtered: 3,
      offset,
      limit: 250,
      returned: items.length,
      worldspaces: [
        { formKey: '00003C:Fallout4.esm', editorId: 'Commonwealth', name: 'Commonwealth', cellCount: 38400 },
        { formKey: '01000B0F:DLCCoast.esm', editorId: 'DLC03FarHarbor', name: 'The Island', cellCount: 17923 },
      ],
      groups: allGroups,
      plugins: ['Fallout4.esm', 'DLCCoast.esm'],
      items,
    });
  });
  getPlacedReferences.mockResolvedValue(JSON.stringify({
    cellFormKey: '0000DD47:Fallout4.esm',
    cellEditorId: 'SanctuaryExt',
    cellName: 'Sanctuary',
    interior: false,
    referenceCount: 0,
    withModelCount: 0,
    references: [],
  }));
});

afterEach(() => {
  cleanup();
  vi.restoreAllMocks();
});

describe('Cell Viewer studio overhaul', () => {
  it('groups cells by worldspace and parent cell (Creation Kit style) and supports flat pagination', async () => {
    render(<CellPanel onClose={() => {}} />);

    expect(await screen.findByText('Commonwealth')).toBeTruthy();
    expect(screen.getByText(/Interiors \(1,419\)/)).toBeTruthy();
    expect(screen.getByText(/Exteriors \(61,727\)/)).toBeTruthy();

    fireEvent.click(screen.getByRole('button', { name: /Commonwealth/ }));
    expect(await screen.findByText('Gunners Plaza')).toBeTruthy();

    fireEvent.click(screen.getByRole('button', { name: /Gunners Plaza/ }));
    expect(await screen.findByText('GunnersPlazaExt')).toBeTruthy();
    expect(screen.getByText('GunnersPlazaExt02')).toBeTruthy();

    fireEvent.click(screen.getByText('GunnersPlazaExt'));
    await waitFor(() => expect(getPlacedReferences).toHaveBeenCalledWith('0000A101:Fallout4.esm'));

    fireEvent.click(screen.getByRole('button', { name: /Flat list/i }));
    expect((await screen.findAllByText('SanctuaryExt')).length).toBeGreaterThanOrEqual(1);
    expect(screen.getByText('Commonwealth (-21, 19)')).toBeTruthy();

    fireEvent.click(screen.getByRole('button', { name: /Load more/ }));
    expect(await screen.findByText('FarHarborExt01')).toBeTruthy();
  });

  it('shows a group fetch failure with a retry instead of an empty group', async () => {
    const base = listCells.getMockImplementation()!;
    let failing = true;
    listCells.mockImplementation(async (query: CellListQuery) => {
      if (query.parentGroup && failing) throw new Error('group backend down');
      return base(query);
    });
    render(<CellPanel onClose={() => {}} />);

    fireEvent.click(await screen.findByRole('button', { name: /Commonwealth/ }));
    fireEvent.click(await screen.findByRole('button', { name: /Gunners Plaza/ }));
    expect(await screen.findByText(/Could not load group: group backend down/)).toBeTruthy();
    expect(screen.queryByText('No cells in this group.')).toBeNull();

    failing = false;
    fireEvent.click(screen.getByRole('button', { name: 'Retry' }));
    expect(await screen.findByText('GunnersPlazaExt')).toBeTruthy();
    expect(screen.queryByText(/Could not load group/)).toBeNull();
  });

  it('drops a group slice that resolves after the search scope changed', async () => {
    const base = listCells.getMockImplementation()!;
    let release: (raw: string) => void = () => {};
    listCells.mockImplementation((query: CellListQuery) => {
      if (query.parentGroup === 'Gunners Plaza') return new Promise<string>(resolve => { release = resolve; });
      return base(query);
    });
    render(<CellPanel onClose={() => {}} />);

    fireEvent.click(await screen.findByRole('button', { name: /Commonwealth/ }));
    fireEvent.click(await screen.findByRole('button', { name: /Gunners Plaza/ }));
    await screen.findByText('Loading cells…');

    fireEvent.change(screen.getByPlaceholderText(/Search cells/), { target: { value: 'sanct' } });
    release(await base({ parentGroup: 'Gunners Plaza', offset: 0 }));
    await new Promise(resolve => setTimeout(resolve, 0));

    expect(screen.queryByText('GunnersPlazaExt')).toBeNull();
  });

  it('releases the load-more state when a filter change supersedes the request', async () => {
    const base = listCells.getMockImplementation()!;
    listCells.mockImplementation((query: CellListQuery) => (
      (query.offset ?? 0) > 0 ? new Promise<string>(() => {}) : base(query)
    ));
    render(<CellPanel onClose={() => {}} />);

    await screen.findByText('Commonwealth');
    fireEvent.click(screen.getByRole('button', { name: /Flat list/i }));
    fireEvent.click(await screen.findByRole('button', { name: /Load more/ }));
    expect(screen.getByRole('button', { name: /Loading more cells/ })).toBeTruthy();

    fireEvent.change(screen.getByPlaceholderText(/Search cells/), { target: { value: 'sanct' } });
    expect(screen.queryByRole('button', { name: /Loading more cells/ })).toBeNull();
  });

  it('launches secondary viewport and independent cell windows', async () => {
    const openSpy = vi.spyOn(window, 'open').mockReturnValue(window);
    // Regression: numbering restarts in each window, so "New window" in cell-window-2 targets itself.
    localStorage.setItem('fo4ide.cellWindowCounter', '4');
    render(<CellPanel onClose={() => {}} />);

    fireEvent.click(screen.getByRole('button', { name: /Pop out viewport/i }));
    expect(openSpy).toHaveBeenCalledWith(expect.stringMatching(/#\/popout\/cell-viewport\?(.*&)?ch=/), expect.stringMatching(/^fo4ide-cell-viewport-/));

    fireEvent.click(screen.getByRole('button', { name: /New window/i }));
    expect(openSpy).toHaveBeenCalledWith(expect.stringContaining('#/popout/cell-window-5'), 'fo4ide-cell-window-5');

    fireEvent.click(screen.getByRole('button', { name: /New window/i }));
    expect(openSpy).toHaveBeenCalledWith(expect.stringContaining('#/popout/cell-window-6'), 'fo4ide-cell-window-6');
  });

  it('toggles collapsible Browser and Tools docks and supports standalone window mode', () => {
    const { container } = render(<CellPanel standalone onClose={() => {}} />);
    expect(container.querySelector('.cell-studio-overlay')).toBeNull();
    expect(container.querySelector('.cell-studio-standalone')).not.toBeNull();
    expect(container.querySelector('.cell-browser-sidebar')).not.toBeNull();
    expect(container.querySelector('.cell-tools-dock')).not.toBeNull();

    fireEvent.click(screen.getByRole('button', { name: /^Browser$/i }));
    expect(container.querySelector('.cell-browser-sidebar')).toBeNull();

    fireEvent.click(screen.getByRole('button', { name: /^Tools$/i }));
    expect(container.querySelector('.cell-tools-dock')).toBeNull();
  });

  it('sends the chosen cell type and worldspace filters to the cell list', async () => {
    render(<CellPanel onClose={() => {}} />);
    await screen.findByText('Commonwealth');

    fireEvent.click(screen.getByRole('button', { name: /^Exteriors \(/ }));
    await waitFor(() => expect(listCells).toHaveBeenLastCalledWith(expect.objectContaining({ kind: 'exterior' })));

    fireEvent.click(screen.getByRole('button', { name: /^Interiors \(/ }));
    await waitFor(() => expect(listCells).toHaveBeenLastCalledWith(expect.objectContaining({ kind: 'interior' })));
    expect((screen.getByLabelText('Filter by worldspace') as HTMLSelectElement).disabled).toBe(true);

    fireEvent.click(screen.getByRole('button', { name: /^All \(/ }));
    await waitFor(() => expect(listCells).toHaveBeenLastCalledWith(expect.objectContaining({ kind: 'all' })));

    fireEvent.change(screen.getByLabelText('Filter by worldspace'), { target: { value: '01000B0F:DLCCoast.esm' } });
    await waitFor(() => expect(listCells).toHaveBeenLastCalledWith(expect.objectContaining({ worldspace: '01000B0F:DLCCoast.esm' })));
  });
});
