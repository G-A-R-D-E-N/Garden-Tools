import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import CellPanel from './CellPanel';
import type { Backend, CellHost } from '../../core/backend';

const bridge = vi.hoisted(() => ({
  refs: vi.fn<CellHost['GetPlacedReferences']>(),
  resolve: vi.fn<CellHost['ResolveWorldspace']>(),
  getLand: vi.fn<CellHost['GetCellLand']>(),
  setLand: vi.fn<CellHost['SetCellLand']>(),
  getWorld: vi.fn<CellHost['GetWorldProperties']>(),
  setWorld: vi.fn<CellHost['SetWorldProperties']>(),
  save: vi.fn<Backend['SavePlugin']>(),
  pick: vi.fn(),
}));

vi.mock('../../core/backend', () => ({
  getCell: () => ({
    GetPlugins: async () => '["Fallout4.esm","Patch.esp"]',
    SearchCells: async () => '[]',
    SearchWorldspaces: async () => '[]',
    GetPlacedReferences: bridge.refs,
    ResolveWorldspace: bridge.resolve,
    GetCellProperties: async () => '{"values":{},"descriptors":[]}',
    GetCellLand: bridge.getLand,
    SetCellLand: bridge.setLand,
    GetWorldProperties: bridge.getWorld,
    SetWorldProperties: bridge.setWorld,
    GetWorldRegions: async () => '{"worldspace":"00003C:Fallout4.esm","regions":[],"unreadable":[]}',
  }),
  getBackend: () => ({
    SavePlugin: bridge.save,
    GetActivePlugins: async () => '[]',
    CreatePlugin: async () => 'ok',
    OpenPlugin: async () => '{"sessionId":7}',
  }),
}));
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ pickPlugin: bridge.pick }) }));

const CELL_A = '000A01:Fallout4.esm';
const CELL_B = '000B02:Fallout4.esm';
const WORLD = '00003C:Fallout4.esm';

const land = (cell: string, heights: number[]) =>
  JSON.stringify({ cellFormKey: cell, landFormKey: `L${cell}`, width: 2, height: 2, offset: 0, heights });
const world = (water: number) => JSON.stringify({
  formKey: WORLD,
  descriptors: [{ name: 'WaterHeight', label: 'Water height', kind: 'scalar', minimum: -3.4e38, maximum: 3.4e38, targets: [] }],
  values: { WaterHeight: water },
});

beforeEach(() => {
  vi.resetAllMocks();
  localStorage.clear();
  bridge.refs.mockImplementation(async id => JSON.stringify({ cellFormKey: id, cellEditorId: `Cell${id}`, interior: false, references: [] }));
  bridge.resolve.mockResolvedValue(JSON.stringify({ worldspaceFormKey: WORLD }));
  bridge.getLand.mockImplementation(async id => land(id, id === CELL_A ? [1, 2, 3, 4] : [5, 6, 7, 8]));
  bridge.setLand.mockResolvedValue('ok');
  bridge.getWorld.mockResolvedValue(world(12.5));
  bridge.setWorld.mockResolvedValue('ok');
  bridge.save.mockResolvedValue('Saved');
  bridge.pick.mockResolvedValue({ target: 'Patch.esp' });
});
afterEach(() => { cleanup(); localStorage.clear(); });

async function loadCell(id: string) {
  const search = await screen.findByPlaceholderText(/Search cells/);
  await waitFor(() => expect((search as HTMLInputElement).disabled).toBe(false));
  fireEvent.change(search, { target: { value: id } });
  fireEvent.click(screen.getByRole('button', { name: 'Load Cell' }));
  await screen.findByRole('tab', { name: 'Terrain' });
}

const heights = () => (screen.getByLabelText('Heights') as HTMLTextAreaElement).value;

describe('Cell Viewer terrain and worldspace tabs', () => {
  it('mounts the terrain and world panels through the detail tabs after a load', async () => {
    render(<CellPanel onClose={() => {}} />);
    await loadCell(CELL_A);
    fireEvent.click(screen.getByRole('tab', { name: 'Terrain' }));
    await waitFor(() => expect(heights()).toBe('1 2\n3 4'));
    fireEvent.click(screen.getByRole('tab', { name: 'World' }));
    expect(await screen.findByLabelText('World Water height')).toBeTruthy();
    expect(bridge.getLand).toHaveBeenCalledExactlyOnceWith(CELL_A);
    expect(bridge.getWorld).toHaveBeenCalledExactlyOnceWith(WORLD);
  });

  it('drops the previous cell terrain when another cell loads', async () => {
    localStorage.setItem('cell.detailTab', 'terrain');
    render(<CellPanel onClose={() => {}} />);
    await loadCell(CELL_A);
    await waitFor(() => expect(heights()).toBe('1 2\n3 4'));
    let release: (raw: string) => void = () => {};
    bridge.getLand.mockImplementationOnce(() => new Promise<string>(resolve => { release = resolve; }));
    fireEvent.change(screen.getByPlaceholderText(/Search cells/), { target: { value: CELL_B } });
    fireEvent.click(screen.getByRole('button', { name: 'Load Cell' }));
    await waitFor(() => expect(screen.queryByLabelText('Heights')).toBeNull());
    release(land(CELL_B, [5, 6, 7, 8]));
    await waitFor(() => expect(heights()).toBe('5 6\n7 8'));
  });

  it('shows a terrain read failure instead of the no-terrain placeholder', async () => {
    bridge.getLand.mockRejectedValue(new Error('terrain read failed'));
    render(<CellPanel onClose={() => {}} />);
    await loadCell(CELL_A);
    fireEvent.click(screen.getByRole('tab', { name: 'Terrain' }));
    expect(await screen.findByText('terrain read failed')).toBeTruthy();
    expect(screen.queryByText('This cell has no terrain.')).toBeNull();
  });

  it('keeps terrain on screen when a reload fails', async () => {
    localStorage.setItem('cell.detailTab', 'terrain');
    render(<CellPanel onClose={() => {}} />);
    await loadCell(CELL_A);
    await waitFor(() => expect(heights()).toBe('1 2\n3 4'));
    bridge.getLand.mockRejectedValueOnce(new Error('reload failed'));
    fireEvent.change(screen.getByLabelText('Heights'), { target: { value: '9 9 9 9' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save terrain' }));
    await waitFor(() => expect(bridge.setLand).toHaveBeenCalled());
    expect(screen.getByLabelText('Heights')).toBeTruthy();
    expect(await screen.findByText('reload failed')).toBeTruthy();
    expect(screen.queryByText('This cell has no terrain.')).toBeNull();
  });

  it('reloads the terrain when the patch refuses a save over its own', async () => {
    localStorage.setItem('cell.detailTab', 'terrain');
    render(<CellPanel onClose={() => {}} />);
    await loadCell(CELL_A);
    await waitFor(() => expect(heights()).toBe('1 2\n3 4'));
    bridge.getLand.mockResolvedValue(land(CELL_A, [6, 6, 6, 6]));
    bridge.setLand.mockRejectedValueOnce(new Error('CellLandStale: this patch already has its own terrain for this cell'));
    fireEvent.change(screen.getByLabelText('Heights'), { target: { value: '9 9 9 9' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save terrain' }));
    await waitFor(() => expect(heights()).toBe('6 6\n6 6'));
    expect(bridge.save).not.toHaveBeenCalled();
  });

  it('drops the terrain when the reload after a refusal fails, so the old grid cannot be saved again', async () => {
    localStorage.setItem('cell.detailTab', 'terrain');
    render(<CellPanel onClose={() => {}} />);
    await loadCell(CELL_A);
    await waitFor(() => expect(heights()).toBe('1 2\n3 4'));
    bridge.getLand.mockRejectedValue(new Error('reload failed'));
    bridge.setLand.mockRejectedValueOnce(new Error('CellLandStale: this patch already has its own terrain for this cell'));
    fireEvent.change(screen.getByLabelText('Heights'), { target: { value: '9 9 9 9' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save terrain' }));
    expect(await screen.findByText('reload failed')).toBeTruthy();
    expect(screen.queryByLabelText('Heights')).toBeNull();
  });

  it('saves terrain and world edits into the chosen patch plugin', async () => {
    localStorage.setItem('cell.detailTab', 'terrain');
    render(<CellPanel onClose={() => {}} />);
    await loadCell(CELL_A);
    await waitFor(() => expect(heights()).toBe('1 2\n3 4'));
    fireEvent.change(screen.getByLabelText('Heights'), { target: { value: '9 9 9 9' } });
    bridge.getLand.mockResolvedValue(land(CELL_A, [9, 9, 9, 9]));
    fireEvent.click(screen.getByRole('button', { name: 'Save terrain' }));
    await waitFor(() => expect(bridge.setLand).toHaveBeenCalledExactlyOnceWith(CELL_A, 'Patch.esp', [9, 9, 9, 9], 7));
    await waitFor(() => expect(heights()).toBe('9 9\n9 9'));
    expect(bridge.save).toHaveBeenCalledWith('Patch.esp', '');
    expect(bridge.refs).toHaveBeenCalledTimes(1);

    fireEvent.click(screen.getByRole('tab', { name: 'World' }));
    const water = await screen.findByLabelText('World Water height');
    bridge.getWorld.mockResolvedValue(world(40));
    fireEvent.change(water, { target: { value: '40' } });
    fireEvent.keyDown(water, { key: 'Enter' });
    await waitFor(() => expect(bridge.setWorld).toHaveBeenCalledExactlyOnceWith(WORLD, 'Patch.esp', { WaterHeight: 40 }, 7));
    await waitFor(() => expect((screen.getByLabelText('World Water height') as HTMLInputElement).value).toBe('40'));
    expect(bridge.refs).toHaveBeenCalledTimes(1);
  });
});

const openLog = () => fireEvent.click(screen.getByRole('button', { name: /^Log/ }));

describe('Cell Viewer rejects malformed terrain and worldspace replies', () => {
  it.each([
    ['too few fields', '{}'],
    ['a zero width', '{"offset":0,"width":0,"height":2,"heights":[]}'],
    ['a fractional height', '{"offset":0,"width":2,"height":1.5,"heights":[1]}'],
    ['a non-numeric offset', '{"offset":"0","width":1,"height":1,"heights":[1]}'],
    ['a non-numeric sample', '{"offset":0,"width":2,"height":1,"heights":[1,null]}'],
  ])('logs a terrain reply with %s as a read failure', async (_, raw) => {
    bridge.getLand.mockResolvedValue(raw);
    render(<CellPanel onClose={() => {}} />);
    await loadCell(CELL_A);
    openLog();
    expect(await screen.findByText(/✗ terrain: unexpected terrain reply$/)).toBeTruthy();
  });

  it('logs a malformed worldspace reply and mounts no world fields', async () => {
    localStorage.setItem('cell.detailTab', 'world');
    bridge.getWorld.mockResolvedValue('{"formKey":"00003C:Fallout4.esm","values":{}}');
    render(<CellPanel onClose={() => {}} />);
    await loadCell(CELL_A);
    await waitFor(() => expect(bridge.getWorld).toHaveBeenCalled());
    openLog();
    expect(await screen.findByText(/✗ worldspace properties: unexpected worldspace properties reply$/)).toBeTruthy();
    expect(screen.queryByLabelText('World Water height')).toBeNull();
  });
});
