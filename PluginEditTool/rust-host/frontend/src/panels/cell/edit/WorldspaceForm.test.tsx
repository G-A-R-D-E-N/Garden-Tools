import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import WorldspaceForm from './WorldspaceForm';
import { splitWorldSections, toggleWorldFlag } from './worldspaceFlags';
import type { WorldPropertiesResult, WorldPropertyDescriptor } from '../../../core/backend';

const d = (name: string, label: string, kind: WorldPropertyDescriptor['kind'], targets: string[] = []): WorldPropertyDescriptor =>
  ({ name, label, kind, minimum: 0, maximum: 0, targets });

const properties = (values: WorldPropertiesResult['values'] = {}): WorldPropertiesResult => ({
  formKey: '00003C:Fallout4.esm',
  descriptors: [
    d('Parent', 'Parent worldspace', 'link', ['WRLD']),
    d('ParentFlags', 'Parent flags', 'flags'),
    d('Climate', 'Climate', 'link', ['CLMT']),
    d('Water', 'Water', 'link', ['WATR']),
    d('DefaultLandHeight', 'Default land height', 'scalar'),
    d('MapNW', 'Map NW cell', 'scalar'),
    d('MapImage', 'Map image', 'text'),
    d('Flags', 'Flags', 'flags'),
    d('Mystery', 'Mystery', 'scalar'),
  ],
  values: {
    Parent: '000800:Fallout4.esm', ParentFlags: 0x05, Climate: '000A11:Fallout4.esm', Water: null,
    DefaultLandHeight: -2048, MapNW: [-4, 5], MapImage: 'Textures/Map.dds', Flags: 0x41, Mystery: 1, ...values,
  },
});

afterEach(cleanup);

describe('Worldspace form', () => {
  it('groups the descriptors into the dedicated sections and keeps an unknown descriptor reachable', () => {
    render(<WorldspaceForm properties={properties()} onEdit={vi.fn(async () => null)} />);
    for (const title of ['Parent worldspace', 'Environment', 'Default heights', 'Map data', 'Flags', 'Other properties']) {
      expect(screen.getByText(title, { selector: 'span' })).toBeTruthy();
    }
    expect((screen.getByLabelText('World Map NW cell') as HTMLInputElement).value).toBe('-4 5');
    expect((screen.getByLabelText('World Mystery') as HTMLInputElement).value).toBe('1');
  });

  it('shows the named flag bits as checkboxes', () => {
    render(<WorldspaceForm properties={properties()} onEdit={vi.fn(async () => null)} />);
    expect((screen.getByLabelText('Small world') as HTMLInputElement).checked).toBe(true);
    expect((screen.getByLabelText('Fixed dimensions') as HTMLInputElement).checked).toBe(true);
    expect((screen.getByLabelText('No sky') as HTMLInputElement).checked).toBe(false);
    expect((screen.getByLabelText('Use land data') as HTMLInputElement).checked).toBe(true);
    expect((screen.getByLabelText('Use map data') as HTMLInputElement).checked).toBe(true);
    expect((screen.getByLabelText('Use LOD data') as HTMLInputElement).checked).toBe(false);
  });

  it('writes the whole flags byte with only the toggled bit changed', async () => {
    const onEdit = vi.fn(async () => null);
    render(<WorldspaceForm properties={properties()} onEdit={onEdit} />);
    fireEvent.click(screen.getByLabelText('No sky'));
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ Flags: 0x61 }));
    fireEvent.click(await screen.findByLabelText('Small world'));
    await waitFor(() => expect(onEdit).toHaveBeenLastCalledWith({ Flags: 0x40 }));
  });

  it('locks a read-only flag group', () => {
    const locked = properties();
    locked.descriptors = locked.descriptors.map(item => ({ ...item, readOnly: item.name === 'Flags' }));
    render(<WorldspaceForm properties={locked} onEdit={vi.fn(async () => null)} />);
    expect((screen.getByLabelText('No sky').closest('fieldset') as HTMLFieldSetElement).disabled).toBe(true);
    expect((screen.getByLabelText('Use water data').closest('fieldset') as HTMLFieldSetElement).disabled).toBe(false);
  });

  it('writes parent flags and shows a refusal from the backend', async () => {
    const onEdit = vi.fn(async () => 'A value is out of range');
    render(<WorldspaceForm properties={properties()} onEdit={onEdit} />);
    fireEvent.click(screen.getByLabelText('Use water data'));
    expect(await screen.findByText('A value is out of range')).toBeTruthy();
    expect(onEdit).toHaveBeenCalledWith({ ParentFlags: 0x0d });
  });

  it('commits a map point array and a text path as single properties', async () => {
    const onEdit = vi.fn(async () => null);
    render(<WorldspaceForm properties={properties()} onEdit={onEdit} />);
    const point = screen.getByLabelText('World Map NW cell');
    fireEvent.change(point, { target: { value: '-10 11' } });
    fireEvent.keyDown(point, { key: 'Enter' });
    await waitFor(() => expect(onEdit).toHaveBeenCalledWith({ MapNW: [-10, 11] }));
    const image = screen.getByLabelText('World Map image');
    fireEvent.change(image, { target: { value: '' } });
    fireEvent.keyDown(image, { key: 'Enter' });
    await waitFor(() => expect(onEdit).toHaveBeenLastCalledWith({ MapImage: null }));
  });
});

describe('worldspace flag helpers', () => {
  it('sets and clears single bits and treats a missing value as zero', () => {
    expect(toggleWorldFlag(null, 0x10, true)).toBe(0x10);
    expect(toggleWorldFlag(0x11, 0x01, false)).toBe(0x10);
    expect(toggleWorldFlag(0x11, 0x01, true)).toBe(0x11);
  });

  it('puts unknown descriptors under Other properties and none under a known section', () => {
    const sections = splitWorldSections([{ name: 'Climate' }, { name: 'Flags' }, { name: 'Zzz' }]);
    const other = sections.find(item => item.section.title === 'Other properties');
    expect(other?.descriptors.map(x => x.name)).toEqual(['Zzz']);
    expect(sections.find(item => item.section.title === 'Environment')?.descriptors.map(x => x.name)).toEqual(['Climate']);
  });
});
