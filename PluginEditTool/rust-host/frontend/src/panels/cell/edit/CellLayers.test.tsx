import { act, cleanup, fireEvent, render, renderHook, screen, waitFor, within } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import CellRecordLayers from './CellRecordLayers';
import { useCellLayers } from './useCellLayers';
import CellReferenceList from './CellReferenceList';
import { sortReferences, statusText } from './cellReferenceRows';
import type { CellPlacedReference } from '../../../core/backend';

const ref = (formKey: string, over: Partial<CellPlacedReference> = {}): CellPlacedReference => ({
  formKey, recordType: 'REFR', baseFormKey: '000802:Fallout4.esm', modelPath: null,
  position: { x: 0, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 }, scale: 1, ...over,
});

const LAYER_A = '000900:Patch.esp';
const LAYER_B = '000901:Patch.esp';
const REFS = [
  ref('000801:Fallout4.esm', { layer: LAYER_A, layerEditorId: 'LayerA' }),
  ref('000802:Fallout4.esm', { layer: LAYER_A, layerEditorId: 'LayerA' }),
  ref('000803:Fallout4.esm', { layer: LAYER_B, layerEditorId: 'LayerB' }),
  ref('000804:Fallout4.esm', { layer: null }),
];

const LIST_REFS = [
  ref('00000A:Fallout4.esm', { editorId: 'Zed', persistent: true }),
  ref('000002:Fallout4.esm', { editorId: 'Alpha', initiallyDisabled: true }),
  ref('000010:Fallout4.esm', { persistent: true, initiallyDisabled: true, layer: '000900:Patch.esp', layerEditorId: 'Props' }),
];

const order = () => within(screen.getAllByRole('rowgroup')[1]).getAllByRole('row').map(r => r.children[0].textContent);

beforeEach(() => { localStorage.clear(); });
afterEach(() => { cleanup(); localStorage.clear(); });

describe('useCellLayers', () => {
  it('collects the layers the references use with their counts and EditorIDs', () => {
    const { result } = renderHook(() => useCellLayers(REFS));
    expect(result.current.layers).toEqual([
      { formKey: LAYER_A, editorId: 'LayerA', count: 2 },
      { formKey: LAYER_B, editorId: 'LayerB', count: 1 },
    ]);
  });

  it('adds the references of a hidden layer to the hidden set and leaves the base set alone', () => {
    const { result } = renderHook(() => useCellLayers(REFS));
    const base = new Set(['000804:Fallout4.esm']);
    expect(result.current.withLayersHidden(base)).toBe(base);
    act(() => result.current.toggleHidden(LAYER_A));
    expect([...result.current.withLayersHidden(base)].sort()).toEqual(['000801:Fallout4.esm', '000802:Fallout4.esm', '000804:Fallout4.esm']);
    expect(base.size).toBe(1);
    act(() => result.current.toggleHidden(LAYER_A));
    expect(result.current.withLayersHidden(base)).toBe(base);
  });

  it('freezes only the references on a frozen layer', () => {
    const { result } = renderHook(() => useCellLayers(REFS));
    act(() => result.current.toggleFrozen(LAYER_B));
    expect(result.current.isFrozen(REFS[2])).toBe(true);
    expect(result.current.isFrozen(REFS[0])).toBe(false);
    expect(result.current.isFrozen(REFS[3])).toBe(false);
  });

  it('keeps the same state object across re-renders so the viewport does not re-run selection effects and snap the camera', () => {
    const { result, rerender } = renderHook(() => useCellLayers(REFS));
    const first = result.current;
    rerender();
    expect(result.current).toBe(first);
    act(() => result.current.toggleHidden(LAYER_A));
    expect(result.current).not.toBe(first);
  });

  it('lists a freshly created layer that no reference uses yet, with count 0', () => {
    const { result } = renderHook(() => useCellLayers(REFS));
    act(() => result.current.remember('000902:Patch.esp', 'Fresh'));
    expect(result.current.layers.find(l => l.formKey === '000902:Patch.esp')).toEqual({ formKey: '000902:Patch.esp', editorId: 'Fresh', count: 0 });
  });
});

function Harness({ selected, onCreate, onAssign }: {
  selected: CellPlacedReference | null;
  onCreate: (id: string) => Promise<string | null>;
  onAssign: (layer: string | null) => Promise<void>;
}) {
  const state = useCellLayers(REFS);
  return <CellRecordLayers state={state} selected={selected} onCreate={onCreate} onAssign={onAssign} />;
}

describe('CellRecordLayers', () => {
  it('lists the layers and toggles show/hide and freeze', () => {
    render(<Harness selected={null} onCreate={vi.fn(async () => null)} onAssign={vi.fn(async () => {})} />);
    expect(screen.getByText('Reference layers (2)')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Hide layer LayerA' }));
    expect(screen.getByRole('button', { name: 'Show layer LayerA' }).getAttribute('aria-pressed')).toBe('true');
    fireEvent.click(screen.getByRole('button', { name: 'Freeze layer LayerB' }));
    expect(screen.getByRole('button', { name: 'Unfreeze layer LayerB' })).toBeTruthy();
    expect(screen.getByRole('button', { name: 'Hide layer LayerB' })).toBeTruthy();
  });

  it('creates a layer from the typed EditorID and clears the box on success', async () => {
    const onCreate = vi.fn(async () => null);
    render(<Harness selected={null} onCreate={onCreate} onAssign={vi.fn(async () => {})} />);
    const create = screen.getByRole('button', { name: 'Create layer' }) as HTMLButtonElement;
    expect(create.disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('New layer name'), { target: { value: '  Props  ' } });
    fireEvent.click(create);
    await waitFor(() => expect(onCreate).toHaveBeenCalledWith('Props'));
    await waitFor(() => expect((screen.getByLabelText('New layer name') as HTMLInputElement).value).toBe(''));
  });

  it('shows the failure and keeps the name when creating fails', async () => {
    render(<Harness selected={null} onCreate={vi.fn(async () => 'No patch plugin chosen.')} onAssign={vi.fn(async () => {})} />);
    fireEvent.change(screen.getByLabelText('New layer name'), { target: { value: 'Props' } });
    fireEvent.keyDown(screen.getByLabelText('New layer name'), { key: 'Enter' });
    expect((await screen.findByRole('alert')).textContent).toBe('No patch plugin chosen.');
    expect((screen.getByLabelText('New layer name') as HTMLInputElement).value).toBe('Props');
  });

  it('assigns the selected reference to a layer and removes it from its layer', () => {
    const onAssign = vi.fn(async () => {});
    render(<Harness selected={REFS[2]} onCreate={vi.fn(async () => null)} onAssign={onAssign} />);
    fireEvent.click(screen.getByRole('button', { name: 'Assign selected to LayerA' }));
    expect(onAssign).toHaveBeenCalledWith(LAYER_A);
    expect((screen.getByRole('button', { name: 'Assign selected to LayerB' }) as HTMLButtonElement).disabled).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: /^Remove .* from its layer$/ }));
    expect(onAssign).toHaveBeenLastCalledWith(null);
  });

  it('cannot assign with nothing selected', () => {
    render(<Harness selected={null} onCreate={vi.fn(async () => null)} onAssign={vi.fn(async () => {})} />);
    expect((screen.getByRole('button', { name: 'Assign selected to LayerA' }) as HTMLButtonElement).disabled).toBe(true);
    expect(screen.queryByRole('button', { name: /from its layer$/ })).toBeNull();
  });
});

describe('reference status and sorting', () => {
  it('names each status flag', () => {
    expect(statusText(LIST_REFS[0])).toBe('Persistent');
    expect(statusText(LIST_REFS[1])).toBe('Initially disabled');
    expect(statusText(LIST_REFS[2])).toBe('Persistent, Initially disabled');
    expect(statusText(ref('000001:Fallout4.esm'))).toBe('');
  });

  it('sorts FormID by its hex value, not as text, and breaks ties by FormID', () => {
    expect(sortReferences(LIST_REFS, 'formId', 'asc').map(r => r.formKey)).toEqual(['000002:Fallout4.esm', '00000A:Fallout4.esm', '000010:Fallout4.esm']);
    expect(sortReferences(LIST_REFS, 'formId', 'desc')[0].formKey).toBe('000010:Fallout4.esm');
    expect(sortReferences(LIST_REFS, 'type', 'asc').map(r => r.formKey)).toEqual(['000002:Fallout4.esm', '00000A:Fallout4.esm', '000010:Fallout4.esm']);
  });

  it('keeps empty values last in both directions', () => {
    expect(sortReferences(LIST_REFS, 'editorId', 'asc').map(r => r.editorId ?? '')).toEqual(['Alpha', 'Zed', '']);
    expect(sortReferences(LIST_REFS, 'editorId', 'desc').map(r => r.editorId ?? '')).toEqual(['Zed', 'Alpha', '']);
  });

  it('does not change the input order', () => {
    const before = LIST_REFS.map(r => r.formKey);
    sortReferences(LIST_REFS, 'status', 'desc');
    expect(LIST_REFS.map(r => r.formKey)).toEqual(before);
  });
});

describe('CellReferenceList', () => {
  it('shows the FormID, status and layer columns for every reference', () => {
    render(<CellReferenceList references={LIST_REFS} selectedKey={null} onSelect={vi.fn()} />);
    expect(screen.getByText('References (3)')).toBeTruthy();
    for (const label of ['FormID', 'EditorID', 'Base', 'Type', 'Status', 'Layer']) {
      expect(screen.getByRole('button', { name: new RegExp(`^${label}`) })).toBeTruthy();
    }
    expect(screen.getByText('Persistent, Initially disabled')).toBeTruthy();
    expect(screen.getByText('Props')).toBeTruthy();
  });

  it('sorts by FormID ascending first, then toggles direction and switches column on header clicks', () => {
    render(<CellReferenceList references={LIST_REFS} selectedKey={null} onSelect={vi.fn()} />);
    expect(order()).toEqual(['000002:Fallout4.esm', '00000A:Fallout4.esm', '000010:Fallout4.esm']);
    const formId = screen.getByRole('button', { name: /^FormID/ });
    expect(formId.closest('th')?.getAttribute('aria-sort')).toBe('ascending');
    fireEvent.click(formId);
    expect(order()).toEqual(['000010:Fallout4.esm', '00000A:Fallout4.esm', '000002:Fallout4.esm']);
    expect(formId.closest('th')?.getAttribute('aria-sort')).toBe('descending');
    fireEvent.click(screen.getByRole('button', { name: /^Status/ }));
    expect(screen.getByRole('button', { name: /^Status/ }).closest('th')?.getAttribute('aria-sort')).toBe('ascending');
    expect(order()[2]).toBe('000010:Fallout4.esm');
  });

  it('selects the reference of a clicked row and marks the selected one', () => {
    const onSelect = vi.fn();
    render(<CellReferenceList references={LIST_REFS} selectedKey="00000A:Fallout4.esm" onSelect={onSelect} />);
    fireEvent.click(screen.getByText('Alpha'));
    expect(onSelect).toHaveBeenCalledWith(LIST_REFS[1]);
    expect(screen.getByText('Zed').closest('tr')?.getAttribute('aria-selected')).toBe('true');
  });

  it('shows the empty hint without a table', () => {
    render(<CellReferenceList references={[]} selectedKey={null} onSelect={vi.fn()} />);
    expect(screen.getByText('Load a cell to list its references.')).toBeTruthy();
    expect(screen.queryByRole('table')).toBeNull();
  });
});
