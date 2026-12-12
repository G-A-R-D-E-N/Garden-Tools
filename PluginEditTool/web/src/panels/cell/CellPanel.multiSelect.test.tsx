import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import CellPanel from './CellPanel';
import { clearCopiedReferences } from './patch/referenceClipboard';

const bridge = vi.hoisted(() => ({
  grid: vi.fn<(...args: unknown[]) => Promise<string>>(),
  refs: vi.fn<(...args: unknown[]) => Promise<string>>(),
  undo: vi.fn<(...args: unknown[]) => Promise<string>>(),
  collision: vi.fn<(...args: unknown[]) => Promise<string>>(),
  del: vi.fn<(...args: unknown[]) => Promise<string>>(),
  dup: vi.fn<(...args: unknown[]) => Promise<string>>(),
  paste: vi.fn<(...args: unknown[]) => Promise<string>>(),
  move: vi.fn<(...args: unknown[]) => Promise<string>>(),
  edit: vi.fn<(...args: unknown[]) => Promise<string>>(),
  save: vi.fn<(...args: unknown[]) => Promise<string>>(),
  pickPlugin: vi.fn<(...args: unknown[]) => Promise<unknown>>(),
  active: vi.fn<(...args: unknown[]) => Promise<string>>(),
  create: vi.fn<(...args: unknown[]) => Promise<string>>(),
  viewport: {
    props: null as null | {
      selectedKey?: string | null;
      selectedKeys?: ReadonlySet<string>;
      onSelect: (r: typeof refA | null) => void;
      onSelectMany?: (keys: string[], primary: string | null) => void;
      onTransformEnd?: (refs: (typeof refA)[]) => void;
      onDeleteSelected?: () => void;
      onDuplicateSelected?: () => void;
      loadCollision?: (modelPath: string) => Promise<unknown>;
    },
  },
}));

vi.mock('../../core/backend', () => ({
  getCell: () => ({
    GetPlugins: async () => '["Fallout4.esm"]',
    SearchCells: async () => '[]',
    SearchWorldspaces: async () => '[]',
    GetPlacedReferencesAtGrid: bridge.grid,
    GetPlacedReferences: bridge.refs,
    GetGeometryBatch: async () => '{"count":0,"geometry":{}}',
    GetGeometryBatchProgress: async () => '{"done":0,"total":0}',
    GetCellProperties: async () => '{"values":{},"descriptors":[]}',
    GetCellEditHistory: async () => '{"undoCount":0,"redoCount":0}',
    UndoCellEdit: bridge.undo,
    GetCollisionGeometry: bridge.collision,
    DeletePlacedReference: bridge.del,
    DuplicatePlacedReference: bridge.dup,
    PastePlacedReferences: bridge.paste,
    SetPlacedReferenceTransform: bridge.move,
    EditPlacedReference: bridge.edit,
    ResolveWorldspace: async () => '{"worldspaceFormKey":null}',
    GetCellLand: async () => { throw new Error('CellLandMissing: the fixture cell has no LAND'); },
  }),
  getBackend: () => ({ SavePlugin: bridge.save, GetActivePlugins: bridge.active, CreatePlugin: bridge.create }),
}));
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ pickPlugin: bridge.pickPlugin }) }));
vi.mock('./viewport/CellViewport', () => ({
  default: (props: NonNullable<typeof bridge.viewport.props>) => { bridge.viewport.props = props; return null; },
}));

const refA = {
  formKey: '0A1:Fallout4.esm', editorId: 'CrateA', recordType: 'REFR', baseFormKey: '0B1:Fallout4.esm',
  modelPath: 'A.nif', position: { x: 0, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 }, scale: 1,
};
const refB = { ...refA, formKey: '0A2:Fallout4.esm', editorId: 'CrateB', position: { x: 10, y: 0, z: 0 } };
const refC = { ...refA, formKey: '0A3:Fallout4.esm', editorId: 'CrateC', position: { x: 20, y: 0, z: 0 } };

async function loadCell() {
  render(<CellPanel onClose={() => {}} />);
  fireEvent.click(screen.getByRole('button', { name: /Load Cell/ }));
  await screen.findByText(/Loaded 3 reference/);
}

beforeEach(() => {
  vi.resetAllMocks();
  localStorage.clear();
  localStorage.setItem('cell.pickMode', 'grid');
  localStorage.setItem('cell.worldspace', '00003C:Fallout4.esm');
  localStorage.setItem('cell.gridX', '1');
  localStorage.setItem('cell.gridY', '0');
  bridge.viewport.props = null;
  clearCopiedReferences();
  const reply = JSON.stringify({ cellFormKey: '0C1:Fallout4.esm', cellEditorId: 'TestCell', references: [refA, refB, refC], withModelCount: 3 });
  bridge.grid.mockResolvedValue(reply);
  bridge.refs.mockResolvedValue(reply);
  bridge.del.mockResolvedValue('OK');
  let n = 0;
  bridge.dup.mockImplementation(async () => JSON.stringify({ newFormKey: `0F${++n}:CellEdits.esp` }));
  bridge.move.mockResolvedValue('OK');
  bridge.edit.mockResolvedValue('{}');
  bridge.save.mockResolvedValue('');
  bridge.pickPlugin.mockResolvedValue({ target: 'CellEdits.esp', extra: '' });
  bridge.create.mockResolvedValue("Created new plugin 'CellEdits.esp' in MO2 overwrite.");
  bridge.active.mockResolvedValue(JSON.stringify([{ Name: 'Fallout4.esm', Kind: 'master', LoadOrder: 0, Editable: false }]));
});

afterEach(() => { cleanup(); localStorage.clear(); });

describe('Cell Viewer multi-selection', () => {
  it('passes the whole selection to the viewport and keeps the chosen primary', async () => {
    await loadCell();
    act(() => { bridge.viewport.props?.onSelectMany?.([refA.formKey, refB.formKey], refB.formKey); });
    expect([...bridge.viewport.props!.selectedKeys!].sort()).toEqual([refA.formKey, refB.formKey]);
    expect(bridge.viewport.props!.selectedKey).toBe(refB.formKey);
  });

  it('a plain single selection collapses the multi-selection', async () => {
    await loadCell();
    act(() => { bridge.viewport.props?.onSelectMany?.([refA.formKey, refB.formKey], refB.formKey); });
    act(() => { bridge.viewport.props?.onSelect(refC); });
    expect([...bridge.viewport.props!.selectedKeys!]).toEqual([refC.formKey]);
  });

  it('deletes every selected reference in one batch with one save', async () => {
    await loadCell();
    act(() => { bridge.viewport.props?.onSelectMany?.([refA.formKey, refB.formKey], refB.formKey); });
    act(() => { bridge.viewport.props?.onDeleteSelected?.(); });
    await waitFor(() => expect(bridge.del).toHaveBeenCalledTimes(2));
    expect(bridge.del.mock.calls.map(c => c[0]).sort()).toEqual([refA.formKey, refB.formKey]);
    await waitFor(() => expect(bridge.save).toHaveBeenCalledTimes(1));
  });

  it('duplicates every selected reference in one batch and selects the copies', async () => {
    await loadCell();
    bridge.refs.mockResolvedValue(JSON.stringify({
      cellFormKey: '0C1:Fallout4.esm', references: [refA, refB, refC, { ...refA, formKey: '0F1:CellEdits.esp' }, { ...refB, formKey: '0F2:CellEdits.esp' }],
    }));
    act(() => { bridge.viewport.props?.onSelectMany?.([refA.formKey, refB.formKey], refB.formKey); });
    act(() => { bridge.viewport.props?.onDuplicateSelected?.(); });
    await waitFor(() => expect(bridge.dup).toHaveBeenCalledTimes(2));
    await waitFor(() => expect(bridge.save).toHaveBeenCalledTimes(1));
    await waitFor(() => expect([...bridge.viewport.props!.selectedKeys!].sort()).toEqual(['0F1:CellEdits.esp', '0F2:CellEdits.esp']));
  });

  it('Ctrl+C copies the selection and Ctrl+Shift+V pastes it in place in one call and selects the copies', async () => {
    await loadCell();
    bridge.paste.mockResolvedValue(JSON.stringify({ pasted: [{ formKey: refA.formKey, newFormKey: '0F1:CellEdits.esp' }, { formKey: refB.formKey, newFormKey: '0F2:CellEdits.esp' }] }));
    bridge.refs.mockResolvedValue(JSON.stringify({
      cellFormKey: '0C1:Fallout4.esm', references: [refA, refB, refC, { ...refA, formKey: '0F1:CellEdits.esp' }, { ...refB, formKey: '0F2:CellEdits.esp' }],
    }));
    act(() => { bridge.viewport.props?.onSelectMany?.([refA.formKey, refB.formKey], refB.formKey); });
    fireEvent.keyDown(window, { key: 'c', ctrlKey: true });
    fireEvent.keyDown(window, { key: 'V', ctrlKey: true, shiftKey: true });
    await waitFor(() => expect(bridge.paste).toHaveBeenCalledTimes(1));
    expect(bridge.paste).toHaveBeenCalledWith('CellEdits.esp', '0C1:Fallout4.esm', [
      { formKey: refA.formKey, x: 0, y: 0, z: 0, rx: 0, ry: 0, rz: 0 },
      { formKey: refB.formKey, x: 10, y: 0, z: 0, rx: 0, ry: 0, rz: 0 },
    ]);
    await waitFor(() => expect(bridge.save).toHaveBeenCalledTimes(1));
    await waitFor(() => expect([...bridge.viewport.props!.selectedKeys!].sort()).toEqual(['0F1:CellEdits.esp', '0F2:CellEdits.esp']));
  });

  it('rolls back the earlier deletes when a later one fails and does not save', async () => {
    await loadCell();
    bridge.undo.mockResolvedValue('OK');
    bridge.del.mockResolvedValueOnce('OK').mockRejectedValueOnce(new Error('boom'));
    act(() => { bridge.viewport.props?.onSelectMany?.([refA.formKey, refB.formKey], refB.formKey); });
    act(() => { bridge.viewport.props?.onDeleteSelected?.(); });
    await waitFor(() => expect(bridge.undo).toHaveBeenCalledTimes(1));
    expect(bridge.save).not.toHaveBeenCalled();
  });

  it('rolls back the earlier duplicates when a later one fails', async () => {
    await loadCell();
    bridge.undo.mockResolvedValue('OK');
    bridge.dup.mockReset();
    bridge.dup.mockResolvedValueOnce(JSON.stringify({ newFormKey: '0F1:CellEdits.esp' })).mockRejectedValueOnce(new Error('boom'));
    act(() => { bridge.viewport.props?.onSelectMany?.([refA.formKey, refB.formKey], refB.formKey); });
    act(() => { bridge.viewport.props?.onDuplicateSelected?.(); });
    await waitFor(() => expect(bridge.undo).toHaveBeenCalledTimes(1));
    expect(bridge.save).not.toHaveBeenCalled();
  });

  it('logs a collision load failure', async () => {
    await loadCell();
    bridge.collision.mockRejectedValue(new Error('no collision'));
    await expect(bridge.viewport.props!.loadCollision!('A.nif')).resolves.toBeNull();
    fireEvent.click(screen.getByRole('button', { name: /^Log/ }));
    expect(await screen.findByText(/collision A\.nif: no collision/)).toBeTruthy();
  });

  it('writes a moved group in one batch through onTransformEnd', async () => {
    await loadCell();
    act(() => {
      bridge.viewport.props?.onTransformEnd?.([
        { ...refA, position: { x: 5, y: 0, z: 0 } }, { ...refB, position: { x: 15, y: 0, z: 0 } },
      ]);
    });
    await waitFor(() => expect(bridge.move).toHaveBeenCalledTimes(2));
    await waitFor(() => expect(bridge.save).toHaveBeenCalledTimes(1));
  });
});
