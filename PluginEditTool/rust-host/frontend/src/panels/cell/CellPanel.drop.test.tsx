import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import CellPanel from './CellPanel';
import type { CellTextureStats } from './viewport/CellViewport';
import type { BaseObjectDragPayload } from '../../assetBrowser/placement/dragPayload';

type DropHandler = (payload: BaseObjectDragPayload, point: { x: number; y: number; z: number }) => void;
type TextureStatsHandler = (stats: CellTextureStats) => void;

const bridge = vi.hoisted(() => ({
  grid: vi.fn<(...args: unknown[]) => Promise<string>>(),
  refs: vi.fn<(...args: unknown[]) => Promise<string>>(),
  geometry: vi.fn<(...args: unknown[]) => Promise<string>>(),
  place: vi.fn<(...args: unknown[]) => Promise<string>>(),
  move: vi.fn<(...args: unknown[]) => Promise<string>>(),
  undo: vi.fn<(...args: unknown[]) => Promise<string>>(),
  save: vi.fn<(...args: unknown[]) => Promise<string>>(),
  pickPlugin: vi.fn<(...args: unknown[]) => Promise<unknown>>(),
  active: vi.fn<(...args: unknown[]) => Promise<string>>(),
  create: vi.fn<(...args: unknown[]) => Promise<string>>(),
  viewport: {
    onPlaceDrop: null as DropHandler | null,
    onTextureStats: null as TextureStatsHandler | null,
    onMoveEnd: null as ((reference: typeof oldRef) => void) | null,
    references: [] as (typeof oldRef)[],
  },
}));

vi.mock('../../core/backend', () => ({
  getCell: () => ({
    GetPlugins: async () => '["Fallout4.esm"]',
    SearchCells: async () => '[]',
    SearchWorldspaces: async () => '[]',
    GetPlacedReferencesAtGrid: bridge.grid,
    GetPlacedReferences: bridge.refs,
    GetGeometryBatch: bridge.geometry,
    GetGeometryBatchProgress: async () => '{"done":0,"total":0}',
    GetCellProperties: async () => '{"values":{},"descriptors":[]}',
    GetCellEditHistory: async () => '{"undoCount":1,"redoCount":0}',
    PlaceReferences: bridge.place,
    EditPlacedReferences: bridge.move,
    UndoCellEdit: bridge.undo,
    ResolveWorldspace: async () => '{"worldspaceFormKey":null}',
    GetCellLand: async () => { throw new Error('CellLandMissing: the fixture cell has no LAND'); },
  }),
  getBackend: () => ({ SavePlugin: bridge.save, GetActivePlugins: bridge.active, CreatePlugin: bridge.create }),
}));
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ pickPlugin: bridge.pickPlugin }) }));
vi.mock('./viewport/CellViewport', () => ({
  default: (props: { onPlaceDrop?: DropHandler; onTextureStats?: TextureStatsHandler; onMoveEnd?: (reference: typeof oldRef) => void; references: (typeof oldRef)[] }) => {
    bridge.viewport.onPlaceDrop = props.onPlaceDrop ?? null;
    bridge.viewport.onTextureStats = props.onTextureStats ?? null;
    bridge.viewport.onMoveEnd = props.onMoveEnd ?? null;
    bridge.viewport.references = props.references;
    return null;
  },
}));

const oldRef = {
  formKey: '0A1:Fallout4.esm', editorId: 'OldCrate', recordType: 'REFR', baseFormKey: '0B1:Fallout4.esm',
  modelPath: 'Old.nif', position: { x: 0, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 }, scale: 1,
};
const newRef = {
  ...oldRef, formKey: '0ABC:CellEdits.esp', editorId: 'NewCrate', baseFormKey: '0B2:Fallout4.esm',
  modelPath: 'New.nif', position: { x: 10, y: 20, z: 30 },
};

function geometryReply(json: unknown): Promise<string> {
  const paths = JSON.parse(String(json)) as string[];
  const geometry: Record<string, { shapes: unknown[] }> = {};
  for (const p of paths) geometry[p] = { shapes: [] };
  return Promise.resolve(JSON.stringify({ count: paths.length, geometry }));
}

beforeEach(() => {
  vi.resetAllMocks();
  localStorage.clear();
  localStorage.setItem('cell.pickMode', 'grid');
  localStorage.setItem('cell.worldspace', '00003C:Fallout4.esm');
  localStorage.setItem('cell.gridX', '1');
  localStorage.setItem('cell.gridY', '0');
  bridge.viewport.onPlaceDrop = null;
  bridge.viewport.onTextureStats = null;
  bridge.grid.mockResolvedValue(JSON.stringify({
    cellFormKey: '0C1:Fallout4.esm', cellEditorId: 'TestCell', references: [oldRef], withModelCount: 1,
  }));
  bridge.refs.mockResolvedValue(JSON.stringify({ cellFormKey: '0C1:Fallout4.esm', references: [oldRef, newRef] }));
  bridge.geometry.mockImplementation(geometryReply);
  bridge.place.mockResolvedValue(JSON.stringify({
    plugin: 'CellEdits.esp', cellFormKey: '0C1:Fallout4.esm', created: ['0ABC:CellEdits.esp'], references: [],
  }));
  bridge.move.mockResolvedValue('OK');
  bridge.undo.mockResolvedValue('{}');
  bridge.save.mockResolvedValue('');
  bridge.pickPlugin.mockResolvedValue({ target: 'CellEdits.esp', extra: '' });
  bridge.active.mockResolvedValue(JSON.stringify([{ Name: 'Fallout4.esm', Kind: 'master', LoadOrder: 0, Editable: false }]));
  bridge.create.mockResolvedValue("Created new plugin 'CellEdits.esp' in MO2 overwrite.");
});

afterEach(() => { cleanup(); localStorage.clear(); });

describe('Cell Viewer drop placement', () => {
  it('updates the shared reference only after a gizmo move is saved', async () => {
    let finish: (value: string) => void = () => {};
    bridge.move.mockImplementationOnce(() => new Promise(resolve => { finish = resolve; }));
    render(<CellPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Load Cell/ }));
    await screen.findByText('Loaded 1 reference(s), all 1 unique mesh(es) resolved.');
    const moved = { ...oldRef, position: { x: 50, y: 0, z: 0 } };
    act(() => { bridge.viewport.onMoveEnd?.(moved); });
    await waitFor(() => expect(bridge.move).toHaveBeenCalled());
    expect(bridge.viewport.references[0].position.x).toBe(0);
    await act(async () => { finish('OK'); });
    await waitFor(() => expect(bridge.viewport.references[0].position.x).toBe(50));
  });

  it('does not write a gizmo move after the cell changes while choosing a patch', async () => {
    let choose: (value: unknown) => void = () => {};
    bridge.pickPlugin.mockImplementationOnce(() => new Promise(resolve => { choose = resolve; }));
    render(<CellPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Load Cell/ }));
    await screen.findByText('Loaded 1 reference(s), all 1 unique mesh(es) resolved.');
    act(() => { bridge.viewport.onMoveEnd?.({ ...oldRef, position: { x: 50, y: 0, z: 0 } }); });
    await waitFor(() => expect(bridge.pickPlugin).toHaveBeenCalled());
    bridge.grid.mockResolvedValueOnce(JSON.stringify({ cellFormKey: '0C2:Fallout4.esm', references: [newRef], withModelCount: 1 }));
    fireEvent.click(screen.getByRole('button', { name: /Load Cell/ }));
    await waitFor(() => expect(bridge.grid).toHaveBeenCalledTimes(2));
    await act(async () => { choose({ target: 'CellEdits.esp', extra: '' }); });
    expect(bridge.move).not.toHaveBeenCalled();
  });

  it('keeps the displayed reference at its prior position when saving a gizmo move fails', async () => {
    bridge.save.mockRejectedValueOnce(new Error('save failed'));
    render(<CellPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Load Cell/ }));
    await screen.findByText('Loaded 1 reference(s), all 1 unique mesh(es) resolved.');
    act(() => { bridge.viewport.onMoveEnd?.({ ...oldRef, position: { x: 50, y: 0, z: 0 } }); });
    await waitFor(() => expect(bridge.save).toHaveBeenCalled());
    await waitFor(() => expect(bridge.undo).toHaveBeenCalledExactlyOnceWith('CellEdits.esp'));
    expect(bridge.move).toHaveBeenCalledTimes(1);
    expect(bridge.viewport.references[0].position.x).toBe(0);
  });

  it('does not reload an old cell when a pending placement finishes after another load', async () => {
    let finish: (value: string) => void = () => {};
    bridge.place.mockImplementationOnce(() => new Promise(resolve => { finish = resolve; }));
    render(<CellPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Load Cell/ }));
    await screen.findByText('Loaded 1 reference(s), all 1 unique mesh(es) resolved.');
    const payload: BaseObjectDragPayload = { items: [{ formKey: '0B2:Fallout4.esm', signature: 'STAT', modelPath: 'New.nif', editorId: 'NewCrate' }] };
    act(() => { bridge.viewport.onPlaceDrop?.(payload, { x: 0, y: 0, z: 0 }); });
    await waitFor(() => expect(bridge.place).toHaveBeenCalled());
    bridge.grid.mockResolvedValueOnce(JSON.stringify({ cellFormKey: '0C2:Fallout4.esm', references: [newRef], withModelCount: 1 }));
    fireEvent.click(screen.getByRole('button', { name: /Load Cell/ }));
    await waitFor(() => expect(bridge.grid).toHaveBeenCalledTimes(2));
    await act(async () => { finish(JSON.stringify({ created: [], references: [] })); });
    expect(bridge.refs).not.toHaveBeenCalledWith('0C1:Fallout4.esm');
  });

  it('rejects placement when the cell changes while choosing the patch', async () => {
    let choose: (value: unknown) => void = () => {};
    bridge.pickPlugin.mockImplementationOnce(() => new Promise(resolve => { choose = resolve; }));
    render(<CellPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Load Cell/ }));
    await screen.findByText('Loaded 1 reference(s), all 1 unique mesh(es) resolved.');
    const payload: BaseObjectDragPayload = { items: [{ formKey: '0B2:Fallout4.esm', signature: 'STAT', modelPath: 'New.nif', editorId: 'NewCrate' }] };
    act(() => { bridge.viewport.onPlaceDrop?.(payload, { x: 0, y: 0, z: 0 }); });
    await waitFor(() => expect(bridge.pickPlugin).toHaveBeenCalled());
    bridge.grid.mockResolvedValueOnce(JSON.stringify({ cellFormKey: '0C2:Fallout4.esm', references: [newRef], withModelCount: 1 }));
    fireEvent.click(screen.getByRole('button', { name: /Load Cell/ }));
    await waitFor(() => expect(bridge.grid).toHaveBeenCalledTimes(2));
    await act(async () => { choose({ target: 'CellEdits.esp', extra: '' }); });
    expect(bridge.place).not.toHaveBeenCalled();
  });

  it('places a dropped object, fetches its unseen model and logs the created key', async () => {
    render(<CellPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Load Cell/ }));
    expect(await screen.findByText('Loaded 1 reference(s), all 1 unique mesh(es) resolved.')).toBeTruthy();
    await waitFor(() => expect(bridge.viewport.onPlaceDrop).not.toBeNull());

    const payload: BaseObjectDragPayload = {
      items: [{ formKey: '0B2:Fallout4.esm', signature: 'STAT', modelPath: 'New.nif', editorId: 'NewCrate' }],
    };
    await act(async () => { bridge.viewport.onPlaceDrop?.(payload, { x: 10, y: 20, z: 30 }); });

    await waitFor(() => expect(bridge.place).toHaveBeenCalledTimes(1));
    expect(bridge.place.mock.calls[0][0]).toBe('CellEdits.esp');
    expect(bridge.place.mock.calls[0][1]).toBe('0C1:Fallout4.esm');
    await waitFor(() => expect(bridge.geometry).toHaveBeenLastCalledWith(JSON.stringify(['New.nif'])));

    fireEvent.click(screen.getByRole('button', { name: /^Log \(/ }));
    expect(await screen.findByText(/PlaceReferences ok: created 0ABC:CellEdits\.esp/)).toBeTruthy();
    expect(screen.getByText(/geometry: converting 1 mesh/)).toBeTruthy();
  });

  it('raises the unseen log badge for texture failures only while another sidebar tab is open', async () => {
    const { container } = render(<CellPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Load Cell/ }));
    expect(await screen.findByText('Loaded 1 reference(s), all 1 unique mesh(es) resolved.')).toBeTruthy();
    await waitFor(() => expect(bridge.viewport.onTextureStats).not.toBeNull());
    expect(container.querySelector('.cell-sidebar-tab-dot')).toBeNull();

    await act(async () => {
      bridge.viewport.onTextureStats?.({
        ok: 1,
        resolveFail: 2,
        decodeFail: 0,
        noPath: 0,
        firstFailure: 'textures/missing.dds',
        report: { materialNotFound: 0, noPath: new Map(), missing: new Map() },
      });
    });

    expect(container.querySelector('.cell-sidebar-tab-dot')).not.toBeNull();

    fireEvent.click(screen.getByRole('button', { name: /^Log \(/ }));
    expect(container.querySelector('.cell-sidebar-tab-dot')).toBeNull();
    expect(await screen.findByText(/Textures: 1 loaded, 2 not found/)).toBeTruthy();
    await act(async () => {
      bridge.viewport.onTextureStats?.({
        ok: 0,
        resolveFail: 3,
        decodeFail: 0,
        noPath: 0,
        firstFailure: 'textures/other.dds',
        report: { materialNotFound: 0, noPath: new Map(), missing: new Map() },
      });
    });

    expect(await screen.findByText(/Textures: 0 loaded, 3 not found/)).toBeTruthy();
    expect(container.querySelector('.cell-sidebar-tab-dot')).toBeNull();
  });

  it('does not spam duplicate texture log entries when only loaded ok count increases', async () => {
    render(<CellPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Load Cell/ }));
    expect(await screen.findByText('Loaded 1 reference(s), all 1 unique mesh(es) resolved.')).toBeTruthy();
    await waitFor(() => expect(bridge.viewport.onTextureStats).not.toBeNull());

    const base = {
      resolveFail: 1,
      decodeFail: 0,
      noPath: 0,
      firstFailure: 'textures/missing.dds',
      report: { materialNotFound: 0, noPath: new Map(), missing: new Map() },
    };
    await act(async () => { bridge.viewport.onTextureStats?.({ ...base, ok: 10 }); });
    await act(async () => { bridge.viewport.onTextureStats?.({ ...base, ok: 25 }); });
    await act(async () => { bridge.viewport.onTextureStats?.({ ...base, ok: 50 }); });

    fireEvent.click(screen.getByRole('button', { name: /^Log \(/ }));
    expect(await screen.findByText(/Textures: 10 loaded, 1 not found/)).toBeTruthy();
    expect(screen.queryByText(/Textures: 25 loaded/)).toBeNull();
    expect(screen.queryByText(/Textures: 50 loaded/)).toBeNull();
  });
});
