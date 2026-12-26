import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import CellPanel from '../CellPanel';
import type { CellPlacedReference, CellPropertiesResult, CellPropertyChanges } from '../../../core/backend';

type ViewportProps = {
  references: CellPlacedReference[];
  hiddenRefs: ReadonlySet<string>;
  selectedKey: string | null;
  onSelect?: (ref: CellPlacedReference | null) => void;
  selectedKeys?: ReadonlySet<string>;
  onSelectMany?: (keys: string[], primary: string | null) => void;
};

const rpc = vi.hoisted(() => ({
  viewport: null as ViewportProps | null,
  pick: vi.fn(),
  backend: {
    SavePlugin: vi.fn(),
    GetActivePlugins: vi.fn(async () => JSON.stringify([{ Name: 'Patch.esp', Kind: 'plugin', LoadOrder: 1, Editable: true }])),
    CreatePlugin: vi.fn(),
    CreateRecord: vi.fn(),
  },
  cell: {
    GetPlugins: vi.fn(),
    SearchCells: vi.fn(),
    SearchWorldspaces: vi.fn(),
    ResolveWorldspace: vi.fn(),
    GetPlacedReferencesAtGrid: vi.fn(),
    GetPlacedReferences: vi.fn(),
    GetCellProperties: vi.fn(),
    SetCellProperties: vi.fn(),
    GetCellEditHistory: vi.fn(),
    EditPlacedReference: vi.fn(),
    MoveCellToGrid: vi.fn(),
    UndoCellEdit: vi.fn(),
  },
}));

vi.mock('../../../core/backend', () => ({
  getCell: () => rpc.cell,
  getBackend: () => rpc.backend,
}));
vi.mock('../../../core/useDialogs', () => ({ useDialogs: () => ({ pickPlugin: rpc.pick }) }));
vi.mock('../viewport/CellViewport', () => ({
  default: (props: ViewportProps) => {
    rpc.viewport = props;
    return null;
  },
}));

const CELL = '00ABCD:Fallout4.esm';
const PATCH = 'Patch.esp';
const REF: CellPlacedReference = {
  formKey: '000801:Fallout4.esm',
  editorId: 'Door01',
  recordType: 'REFR',
  baseType: 'DOOR',
  baseFormKey: '000802:Fallout4.esm',
  baseEditorId: 'Door',
  modelPath: null,
  position: { x: 1, y: 2, z: 3 },
  rotation: { x: 0, y: 0, z: 0 },
  scale: 1,
};

const DESCRIPTORS: CellPropertiesResult['descriptors'] = [
  { name: 'WaterHeight', label: 'Water height', kind: 'scalar', minimum: -3.4e38, maximum: 3.4e38, multiple: false, targets: [] },
  { name: 'LightingAmbient', label: 'Ambient color', kind: 'colour', minimum: 0, maximum: 255, multiple: false, targets: [] },
  { name: 'ImageSpace', label: 'Image space', kind: 'link', minimum: 0, maximum: 0, multiple: false, targets: ['IMGS'] },
  { name: 'Water', label: 'Water', kind: 'link', minimum: 0, maximum: 0, multiple: false, targets: ['WATR'] },
  { name: 'Regions', label: 'Regions', kind: 'link', minimum: 0, maximum: 0, multiple: true, targets: ['REGN'] },
];
const START: CellPropertiesResult = {
  cellFormKey: CELL,
  cellEditorId: 'TestCell',
  descriptors: DESCRIPTORS,
  values: {
    WaterHeight: 12.5,
    LightingAmbient: [10, 20, 30],
    ImageSpace: '000A11:Fallout4.esm',
    Water: null,
    Regions: ['000B22:Fallout4.esm', '000B23:Fallout4.esm'],
  },
};

let refs: CellPlacedReference[] = [];
let props: CellPropertiesResult = START;
let undoCount = 0;

const listing = () => JSON.stringify({ cellFormKey: CELL, cellEditorId: 'TestCell', references: refs });

async function openCell() {
  render(<CellPanel onClose={() => {}} />);
  await waitFor(() => expect((screen.getByRole('button', { name: 'Load Cell' }) as HTMLButtonElement).disabled).toBe(false));
  fireEvent.click(screen.getByRole('button', { name: 'Load Cell' }));
  await screen.findByLabelText('Water height');
}

beforeEach(() => {
  vi.resetAllMocks();
  localStorage.clear();
  localStorage.setItem('cell.pickMode', 'grid');
  localStorage.setItem('cell.worldspace', '00003C:Fallout4.esm');
  localStorage.setItem('cell.gridX', '0');
  localStorage.setItem('cell.gridY', '0');
  refs = [REF];
  props = START;
  undoCount = 0;
  rpc.viewport = null;
  rpc.pick.mockResolvedValue({ target: PATCH, extra: '' });
  rpc.backend.SavePlugin.mockResolvedValue('Saved');
  rpc.cell.GetPlugins.mockResolvedValue('["Fallout4.esm"]');
  rpc.cell.SearchCells.mockResolvedValue('[]');
  rpc.cell.SearchWorldspaces.mockResolvedValue('[]');
  rpc.cell.ResolveWorldspace.mockResolvedValue('{}');
  rpc.cell.GetPlacedReferencesAtGrid.mockImplementation(async () => listing());
  rpc.cell.GetPlacedReferences.mockImplementation(async () => listing());
  rpc.cell.GetCellProperties.mockImplementation(async () => JSON.stringify(props));
  rpc.cell.SetCellProperties.mockImplementation(async (_cell: string, _patch: string, changes: CellPropertyChanges) => {
    props = { ...props, values: { ...props.values, ...changes } };
    undoCount += 1;
    return '{}';
  });
  rpc.cell.GetCellEditHistory.mockImplementation(async () => JSON.stringify({ undoCount, redoCount: 0 }));
});
afterEach(() => { cleanup(); localStorage.clear(); });


const LAYER = '000900:Patch.esp';
const withLayer = (over: Partial<CellPlacedReference> = {}): CellPlacedReference => ({ ...REF, layer: LAYER, layerEditorId: 'Props', ...over });

async function openTab(name: string) {
  fireEvent.click(screen.getByRole('button', { name }));
}

describe('Cell Viewer reference layers', () => {
  it('creates a LAYR record in the patch from the Layers tab and lists it', async () => {
    rpc.backend.CreateRecord.mockResolvedValue(JSON.stringify({ formKey: LAYER }));
    await openCell();
    await openTab('Layers');
    fireEvent.change(screen.getByLabelText('New layer name'), { target: { value: 'Props' } });
    fireEvent.click(screen.getByRole('button', { name: 'Create layer' }));
    await waitFor(() => expect(rpc.backend.CreateRecord).toHaveBeenCalledWith(PATCH, 'LAYR', { schema: true, editorId: 'Props' }));
    await waitFor(() => expect(rpc.backend.SavePlugin).toHaveBeenCalledWith(PATCH, ''));
    expect(await screen.findByRole('button', { name: 'Hide layer Props' })).toBeTruthy();
  });

  it('assigns the selected reference to a layer with one EditPlacedReference layer change', async () => {
    refs = [withLayer({ formKey: '000803:Fallout4.esm', editorId: 'Other' }), REF];
    rpc.cell.EditPlacedReference.mockResolvedValue('{}');
    await openCell();
    act(() => rpc.viewport?.onSelect?.(REF));
    await openTab('Layers');
    fireEvent.click(await screen.findByRole('button', { name: 'Assign selected to Props' }));
    await waitFor(() => expect(rpc.cell.EditPlacedReference).toHaveBeenCalledWith(REF.formKey, PATCH, { layer: LAYER }));
  });

  it('hides every reference of a hidden layer in the viewport without touching the hidden-mesh count', async () => {
    refs = [withLayer(), { ...REF, formKey: '000804:Fallout4.esm' }];
    await openCell();
    await openTab('Layers');
    expect(rpc.viewport?.hiddenRefs.size).toBe(0);
    fireEvent.click(await screen.findByRole('button', { name: 'Hide layer Props' }));
    await waitFor(() => expect([...(rpc.viewport?.hiddenRefs ?? [])]).toEqual([REF.formKey]));
    expect(screen.queryByText(/mesh(es)? hidden/)).toBeNull();
    fireEvent.click(screen.getByRole('button', { name: 'Show layer Props' }));
    await waitFor(() => expect(rpc.viewport?.hiddenRefs.size).toBe(0));
  });

  it('a frozen layer refuses selection of its references and still selects others', async () => {
    const other = { ...REF, formKey: '000804:Fallout4.esm', editorId: 'Free' };
    refs = [withLayer(), other];
    await openCell();
    await openTab('Layers');
    fireEvent.click(await screen.findByRole('button', { name: 'Freeze layer Props' }));
    act(() => rpc.viewport?.onSelect?.(refs[0]));
    expect(rpc.viewport?.selectedKey).toBeNull();
    act(() => rpc.viewport?.onSelect?.(other));
    expect(rpc.viewport?.selectedKey).toBe(other.formKey);
    fireEvent.click(screen.getByRole('button', { name: 'Unfreeze layer Props' }));
    act(() => rpc.viewport?.onSelect?.(refs[0]));
    expect(rpc.viewport?.selectedKey).toBe(REF.formKey);
  });

  it('a box selection leaves out references on a frozen layer', async () => {
    const other = { ...REF, formKey: '000804:Fallout4.esm', editorId: 'Free' };
    refs = [withLayer(), other];
    await openCell();
    await openTab('Layers');
    fireEvent.click(await screen.findByRole('button', { name: 'Freeze layer Props' }));
    act(() => rpc.viewport?.onSelectMany?.([REF.formKey, other.formKey], other.formKey));
    expect([...(rpc.viewport?.selectedKeys ?? [])]).toEqual([other.formKey]);
  });

  it('freezing the layer of the selected reference deselects it', async () => {
    refs = [withLayer()];
    await openCell();
    act(() => rpc.viewport?.onSelect?.(refs[0]));
    expect(rpc.viewport?.selectedKey).toBe(REF.formKey);
    await openTab('Layers');
    fireEvent.click(await screen.findByRole('button', { name: 'Freeze layer Props' }));
    await waitFor(() => expect(rpc.viewport?.selectedKey).toBeNull());
  });

  it('shows the plain-text backend message when layer creation is refused', async () => {
    rpc.backend.CreateRecord.mockResolvedValue('LAYR is not supported here');
    await openCell();
    await openTab('Layers');
    fireEvent.change(screen.getByLabelText('New layer name'), { target: { value: 'Props' } });
    fireEvent.click(screen.getByRole('button', { name: 'Create layer' }));
    expect(await screen.findByText(/LAYR is not supported here/)).toBeTruthy();
  });
});

describe('Cell Viewer reference list tab', () => {
  it('lists the references with FormID and status columns and selects on row click', async () => {
    refs = [{ ...REF, persistent: true }, { ...REF, formKey: '000802:Fallout4.esm', editorId: 'Alpha', initiallyDisabled: true }];
    await openCell();
    await openTab('Refs');
    expect(await screen.findByText('References (2)')).toBeTruthy();
    expect(screen.getByText('Persistent')).toBeTruthy();
    expect(screen.getByText('Initially disabled')).toBeTruthy();
    fireEvent.click(screen.getByText('Alpha'));
    expect(rpc.viewport?.selectedKey).toBe('000802:Fallout4.esm');
  });
});

describe('Cell Viewer exterior grid move', () => {
  const exterior: CellPropertiesResult = { ...START, gridX: 3, gridY: 4 };

  it('moves the cell with MoveCellToGrid in the patch and reloads', async () => {
    props = exterior;
    rpc.cell.MoveCellToGrid.mockImplementation(async () => {
      props = { ...exterior, gridX: 5, gridY: 6 };
      return '{}';
    });
    await openCell();
    fireEvent.change(screen.getByLabelText('Grid X'), { target: { value: '5' } });
    fireEvent.change(screen.getByLabelText('Grid Y'), { target: { value: '6' } });
    fireEvent.click(screen.getByRole('button', { name: 'Move' }));
    await waitFor(() => expect(rpc.cell.MoveCellToGrid).toHaveBeenCalledWith(CELL, PATCH, 5, 6));
    await waitFor(() => expect(rpc.backend.SavePlugin).toHaveBeenCalledWith(PATCH, ''));
    await waitFor(() => expect((screen.getByLabelText('Grid X') as HTMLInputElement).value).toBe('5'));
    expect(rpc.cell.SetCellProperties).not.toHaveBeenCalled();
  });

  async function moveWithFailingSave(relocated: boolean, failSave: () => void) {
    props = exterior;
    failSave();
    rpc.cell.MoveCellToGrid.mockResolvedValue(JSON.stringify({ ok: true, relocated, editStamp: '7:2' }));
    rpc.cell.UndoCellEdit.mockResolvedValue('{"ok":true}');
    await openCell();
    fireEvent.change(screen.getByLabelText('Grid X'), { target: { value: '9' } });
    fireEvent.click(screen.getByRole('button', { name: 'Move' }));
  }

  it.each([
    ['rejects', () => rpc.backend.SavePlugin.mockRejectedValue(new Error('disk full'))],
    ['replies with a failure', () => rpc.backend.SavePlugin.mockResolvedValue('Error: disk full')],
  ])('undoes the move by its stamp when the save %s', async (_how, failSave) => {
    await moveWithFailingSave(true, failSave);
    expect((await screen.findByRole('alert')).textContent).toContain('disk full');
    expect(rpc.cell.UndoCellEdit).toHaveBeenCalledExactlyOnceWith(PATCH, null, '7:2');
  });

  it('undoes nothing when the move made no history entry and the save fails', async () => {
    await moveWithFailingSave(false, () => rpc.backend.SavePlugin.mockRejectedValue(new Error('disk full')));
    expect((await screen.findByRole('alert')).textContent).toContain('disk full');
    expect(rpc.cell.UndoCellEdit).not.toHaveBeenCalled();
  });

  it('shows a refused move in the form header', async () => {
    props = exterior;
    rpc.cell.MoveCellToGrid.mockRejectedValue(new Error('Grid square is occupied'));
    await openCell();
    fireEvent.change(screen.getByLabelText('Grid X'), { target: { value: '9' } });
    fireEvent.click(screen.getByRole('button', { name: 'Move' }));
    expect((await screen.findByRole('alert')).textContent).toContain('Grid square is occupied');
  });
});
