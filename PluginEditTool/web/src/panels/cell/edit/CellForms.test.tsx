import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import CellPropertiesPanel from './CellPropertiesPanel';
import { CELL_FORM_SECTIONS } from './cellFormSections';
import type { CellPropertiesResult, CellPropertyDescriptor, CellPropertyValue } from '../../../core/backend';

const scalar = (name: string, label: string): CellPropertyDescriptor =>
  ({ name, label, kind: 'scalar', minimum: -3.4e38, maximum: 3.4e38, multiple: false, targets: [] });
const link = (name: string, label: string, targets: string[], multiple = false): CellPropertyDescriptor =>
  ({ name, label, kind: 'link', minimum: 0, maximum: 0, multiple, targets });
const colour = (name: string, label: string): CellPropertyDescriptor =>
  ({ name, label, kind: 'colour', minimum: 0, maximum: 255, multiple: false, targets: [] });
const flags = (name: string, label: string, maximum: number): CellPropertyDescriptor =>
  ({ name, label, kind: 'flags', minimum: 0, maximum, multiple: false, targets: [] });

const DESCRIPTORS: CellPropertyDescriptor[] = [
  flags('Flags', 'Flags', 65535),
  flags('RecordFlags', 'Record flags', 4294967295),
  colour('LightingAmbient', 'Ambient color'),
  colour('LightingFogFarColor', 'Fog color far'),
  scalar('LightingFogMax', 'Fog max'),
  scalar('LightingLightFadeBegin', 'Light fade begin'),
  scalar('LightingLightFadeEnd', 'Light fade end'),
  flags('LightingInherits', 'Inherit from template', 4294967295),
  link('LightingTemplate', 'Lighting template', ['LGTM']),
  scalar('WaterHeight', 'Water height'),
  link('Water', 'Water', ['WATR']),
  link('ImageSpace', 'Image space', ['IMGS']),
  link('EncounterZone', 'Encounter zone', ['ECZN']),
  link('Location', 'Location', ['LCTN']),
  link('AcousticSpace', 'Acoustic space', ['ASPC']),
  link('MusicType', 'Music type', ['MUSC']),
  link('LockList', 'Lock list', ['FLST', 'NPC_']),
  link('Owner', 'Owner', ['FACT', 'NPC_']),
  scalar('OwnerRank', 'Faction rank'),
  link('Regions', 'Regions', ['REGN'], true),
  link('ExteriorLodWorldspace', 'Exterior LOD worldspace', ['WRLD']),
  scalar('ExteriorLodOffsetX', 'Exterior LOD offset X'),
];

const VALUES: Record<string, CellPropertyValue> = {
  Flags: 2, RecordFlags: 0, LightingAmbient: [1, 2, 3], LightingFogFarColor: [4, 5, 6], LightingFogMax: 1,
  LightingLightFadeBegin: 10, LightingLightFadeEnd: 20, LightingInherits: 0, LightingTemplate: null,
  WaterHeight: 5, Water: '000A01:Fallout4.esm', ImageSpace: null, EncounterZone: null, Location: '000A02:Fallout4.esm',
  AcousticSpace: null, MusicType: null, LockList: null, Owner: null, OwnerRank: null, Regions: ['000B01:Fallout4.esm'],
  ExteriorLodWorldspace: null, ExteriorLodOffsetX: null,
};

const formProps = (over: Partial<CellPropertiesResult> = {}): CellPropertiesResult => ({
  cellFormKey: '00ABCD:Fallout4.esm', cellEditorId: 'Cell', descriptors: DESCRIPTORS, values: VALUES, gridX: 3, gridY: -4, ...over,
});

const sectionOf = (title: string): HTMLElement => {
  const toggle = screen.getByRole('button', { name: title });
  return toggle.closest('.cell-section') as HTMLElement;
};

beforeEach(() => { localStorage.clear(); });
afterEach(() => { cleanup(); localStorage.clear(); });

describe('Cell form sections', () => {
  it('groups the descriptors into Common data, Lighting, Ownership and Exterior forms', () => {
    render(<CellPropertiesPanel properties={formProps()} onEdit={vi.fn(async () => null)} />);
    for (const title of ['Common data', 'Lighting', 'Ownership', 'Exterior']) {
      expect(screen.getByRole('button', { name: title })).toBeTruthy();
    }
    const common = within(sectionOf('Common data'));
    for (const label of ['Water height', 'Water', 'Location', 'Encounter zone', 'Music type', 'Acoustic space', 'Lock list']) {
      expect(common.getByLabelText(label)).toBeTruthy();
    }
    expect(common.getByLabelText('Public area')).toBeTruthy();
    expect(common.getByLabelText('Off limits')).toBeTruthy();
    expect(within(sectionOf('Lighting')).getByLabelText('Image space')).toBeTruthy();
    expect(within(sectionOf('Ownership')).getByLabelText('Faction rank')).toBeTruthy();
    expect(within(sectionOf('Exterior')).getByLabelText('Regions')).toBeTruthy();
    expect(within(sectionOf('Exterior')).getByLabelText('Exterior LOD worldspace')).toBeTruthy();
  });

  it('puts every descriptor the native side sends into exactly one section', () => {
    const named = CELL_FORM_SECTIONS.flatMap(s => s.names);
    expect(new Set(named).size).toBe(named.length);
    for (const d of DESCRIPTORS) expect(named).toContain(d.name);
  });

  it('lists a descriptor no form claims under Other properties instead of dropping it', () => {
    const extra = scalar('FutureField', 'Future field');
    render(<CellPropertiesPanel properties={formProps({ descriptors: [...DESCRIPTORS, extra], values: { ...VALUES, FutureField: 7 } })} onEdit={vi.fn(async () => null)} />);
    expect(within(sectionOf('Other properties')).getByLabelText('Future field')).toBeTruthy();
  });

  it('shows every form when the backend gives no grid information', () => {
    render(<CellPropertiesPanel properties={formProps({ gridX: undefined, gridY: undefined })} onEdit={vi.fn(async () => null)} />);
    expect(screen.getByRole('button', { name: 'Exterior' })).toBeTruthy();
    expect(screen.getByLabelText('Ambient color')).toBeTruthy();
  });
});

describe('Common data form', () => {
  it('Off limits writes the record flag bit and leaves the DATA flags alone', async () => {
    const onEdit = vi.fn(async () => null);
    render(<CellPropertiesPanel properties={formProps()} onEdit={onEdit} />);
    fireEvent.click(screen.getByLabelText('Off limits'));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ RecordFlags: 0x20000 }));
    expect(onEdit).toHaveBeenCalledTimes(1);
  });

  it('keeps the other record flag bits when one is cleared and locks Persistent', async () => {
    const onEdit = vi.fn(async () => null);
    render(<CellPropertiesPanel properties={formProps({ values: { ...VALUES, RecordFlags: 0x00080000 | 0x400 | 0x20000 } })} onEdit={onEdit} />);
    expect((screen.getByLabelText('Persistent') as HTMLInputElement).disabled).toBe(true);
    expect((screen.getByLabelText("Can't wait") as HTMLInputElement).checked).toBe(true);
    fireEvent.click(screen.getByLabelText("Can't wait"));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ RecordFlags: 0x20400 }));
  });

  it('has no unknown-bits box on the record flags, only on the DATA flags', () => {
    render(<CellPropertiesPanel properties={formProps()} onEdit={vi.fn(async () => null)} />);
    expect(screen.getAllByLabelText('Unknown bits')).toHaveLength(1);
  });

  it('the high record flag bits round-trip as an unsigned value', async () => {
    const onEdit = vi.fn(async () => null);
    render(<CellPropertiesPanel properties={formProps({ values: { ...VALUES, RecordFlags: 0x80000000 } })} onEdit={onEdit} />);
    fireEvent.click(screen.getByLabelText('Off limits'));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ RecordFlags: 0x80020000 }));
  });

  it('clears the Location link with null and shows an empty-string link as empty', async () => {
    const onEdit = vi.fn(async () => null);
    render(<CellPropertiesPanel properties={formProps({ values: { ...VALUES, Music: '', MusicType: '' } })} onEdit={onEdit} />);
    expect((screen.getByLabelText('Music type') as HTMLInputElement).value).toBe('');
    expect((screen.getByRole('button', { name: 'Clear Music type' }) as HTMLButtonElement).disabled).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: 'Clear Location' }));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ Location: null }));
  });

  it('sends the water height as a number', async () => {
    const onEdit = vi.fn(async () => null);
    render(<CellPropertiesPanel properties={formProps()} onEdit={onEdit} />);
    const input = screen.getByLabelText('Water height');
    fireEvent.change(input, { target: { value: '-12.5' } });
    fireEvent.keyDown(input, { key: 'Enter' });
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ WaterHeight: -12.5 }));
  });
});

describe('Lighting form', () => {
  it('shows the template inherit flags and writes the combined bitmask', async () => {
    const onEdit = vi.fn(async () => null);
    render(<CellPropertiesPanel properties={formProps({ values: { ...VALUES, LightingInherits: 0x1 } })} onEdit={onEdit} />);
    const lighting = within(sectionOf('Lighting'));
    expect((lighting.getByLabelText('Ambient color') as HTMLInputElement).type).toBe('text');
    expect((lighting.getByLabelText('Inherit fog max') as HTMLInputElement).type).toBe('checkbox');
    fireEvent.click(lighting.getByLabelText('Inherit light fade distances'));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ LightingInherits: 0x401 }));
    fireEvent.click(lighting.getByLabelText('Inherit ambient color'));
    await waitFor(() => expect(onEdit).toHaveBeenLastCalledWith({ LightingInherits: 0 }));
  });

  it('edits the extended XCLL fields', async () => {
    const onEdit = vi.fn(async () => null);
    render(<CellPropertiesPanel properties={formProps()} onEdit={onEdit} />);
    const begin = screen.getByLabelText('Light fade begin');
    fireEvent.change(begin, { target: { value: '150' } });
    fireEvent.keyDown(begin, { key: 'Enter' });
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ LightingLightFadeBegin: 150 }));
    const far = screen.getByLabelText('Fog color far');
    fireEvent.change(far, { target: { value: '9 8 7' } });
    fireEvent.keyDown(far, { key: 'Enter' });
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ LightingFogFarColor: [9, 8, 7] }));
  });

  it('picks a lighting template through a search filtered to LGTM', async () => {
    render(<CellPropertiesPanel properties={formProps()} onEdit={vi.fn(async () => null)} />);
    fireEvent.click(screen.getByRole('button', { name: 'Pick Lighting template' }));
    expect(await screen.findByText(/LGTM/)).toBeTruthy();
  });

  it('hides the XCLL fields of an exterior cell without lighting but keeps Image space', () => {
    const none: Record<string, CellPropertyValue> = { ...VALUES };
    for (const key of Object.keys(none)) if (key.startsWith('Lighting')) none[key] = null;
    render(<CellPropertiesPanel properties={formProps({ values: none })} onEdit={vi.fn(async () => null)} />);
    expect(screen.queryByLabelText('Ambient color')).toBeNull();
    expect(screen.queryByLabelText('Fog max')).toBeNull();
    expect(screen.getByLabelText('Image space')).toBeTruthy();
    expect(screen.getByLabelText('Lighting template')).toBeTruthy();
  });

  it('keeps the XCLL fields on an interior cell even when none is stored yet', () => {
    const none: Record<string, CellPropertyValue> = { ...VALUES };
    for (const key of Object.keys(none)) if (key.startsWith('Lighting')) none[key] = null;
    render(<CellPropertiesPanel properties={formProps({ values: none, gridX: null, gridY: null })} onEdit={vi.fn(async () => null)} />);
    expect(screen.getByLabelText('Ambient color')).toBeTruthy();
  });
});

describe('Ownership form', () => {
  it('sends the owner link and the faction rank', async () => {
    const onEdit = vi.fn(async () => null);
    render(<CellPropertiesPanel properties={formProps({ values: { ...VALUES, Owner: '000C01:Fallout4.esm', OwnerRank: 2 } })} onEdit={onEdit} />);
    const ownership = within(sectionOf('Ownership'));
    expect((ownership.getByLabelText('Owner') as HTMLInputElement).value).toBe('000C01:Fallout4.esm');
    const rank = ownership.getByLabelText('Faction rank');
    fireEvent.change(rank, { target: { value: '5' } });
    fireEvent.keyDown(rank, { key: 'Enter' });
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ OwnerRank: 5 }));
    fireEvent.click(ownership.getByRole('button', { name: 'Clear Owner' }));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ Owner: null }));
  });
});

describe('Exterior form', () => {
  it('hides the Exterior form and the grid on an interior cell', () => {
    render(<CellPropertiesPanel properties={formProps({ gridX: null, gridY: null })} onEdit={vi.fn(async () => null)} onMoveGrid={vi.fn(async () => null)} />);
    expect(screen.queryByRole('button', { name: 'Exterior' })).toBeNull();
    expect(screen.queryByLabelText('Grid X')).toBeNull();
    expect(screen.queryByLabelText('Regions')).toBeNull();
  });

  it('moves the cell to a new grid square through onMoveGrid and not through a property write', async () => {
    const onEdit = vi.fn(async () => null);
    const onMoveGrid = vi.fn(async () => null);
    render(<CellPropertiesPanel properties={formProps()} onEdit={onEdit} onMoveGrid={onMoveGrid} />);
    expect((screen.getByLabelText('Grid X') as HTMLInputElement).value).toBe('3');
    expect((screen.getByLabelText('Grid Y') as HTMLInputElement).value).toBe('-4');
    const move = screen.getByRole('button', { name: 'Move' }) as HTMLButtonElement;
    expect(move.disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('Grid X'), { target: { value: '7' } });
    fireEvent.change(screen.getByLabelText('Grid Y'), { target: { value: '-9' } });
    fireEvent.click(move);
    await waitFor(() => expect(onMoveGrid).toHaveBeenCalledWith(7, -9));
    expect(onEdit).not.toHaveBeenCalled();
  });

  it('shows a refused grid move as an error and refuses a fractional grid without calling', async () => {
    const onMoveGrid = vi.fn(async () => 'Grid square is occupied');
    render(<CellPropertiesPanel properties={formProps()} onEdit={vi.fn(async () => null)} onMoveGrid={onMoveGrid} />);
    fireEvent.change(screen.getByLabelText('Grid X'), { target: { value: '1.5' } });
    expect((screen.getByRole('button', { name: 'Move' }) as HTMLButtonElement).disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('Grid X'), { target: { value: '4' } });
    fireEvent.click(screen.getByRole('button', { name: 'Move' }));
    expect((await screen.findByRole('alert')).textContent).toBe('Grid square is occupied');
  });

  it('adds a region to the multi-link list and edits the exterior LOD offset', async () => {
    const onEdit = vi.fn(async () => null);
    render(<CellPropertiesPanel properties={formProps()} onEdit={onEdit} />);
    fireEvent.click(screen.getByRole('button', { name: 'Remove 000B01:Fallout4.esm from Regions' }));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ Regions: [] }));
    const offset = screen.getByLabelText('Exterior LOD offset X');
    fireEvent.change(offset, { target: { value: '2.5' } });
    fireEvent.keyDown(offset, { key: 'Enter' });
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ ExteriorLodOffsetX: 2.5 }));
  });
});
