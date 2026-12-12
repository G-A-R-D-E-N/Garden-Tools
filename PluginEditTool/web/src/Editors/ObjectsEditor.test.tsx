import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import ObjectsEditor from './ObjectsEditor';
import { OBJECT_TYPES, lightLook } from './objects/objectData';
import { LINK_TARGETS } from './record/linkTargets';
import { matrixJson, stubRecordBackend, type RowSpec } from './record/recordTestHarness';
import { loadSchema } from './record/schemaFixture';

const CREATED = '000B00:Patch.esp';
let rows: Record<string, string | RowSpec> = {};

function install(extra: Record<string, unknown> = {}) {
  return stubRecordBackend({
    CreateRecord: vi.fn(async () => JSON.stringify({ formKey: CREATED })),
    GetConflictMatrix: async () => {
      const kind = (document.querySelector('select[aria-label="Record kind"]') as HTMLSelectElement).value;
      return matrixJson(kind, CREATED, 'Patch.esp', 'NewObject', rows);
    },
    AddElement: vi.fn(async () => 'ok'),
    RemoveElement: vi.fn(async () => 'ok'),
    ...extra,
  });
}

async function createOne(kind: string, noun: string) {
  render(<ObjectsEditor onBack={() => undefined} />);
  fireEvent.change(screen.getByLabelText('Record kind'), { target: { value: kind } });
  fireEvent.change(screen.getByLabelText(`New ${noun} editor ID`), { target: { value: 'NewObject' } });
  await waitFor(() => expect((screen.getByLabelText(`Create ${noun} in plugin`) as HTMLSelectElement).value).toBe('Patch.esp'));
  fireEvent.click(screen.getByRole('button', { name: `New ${noun}` }));
  await screen.findByText(/Editing NewObject/);
}

afterEach(cleanup);

describe('ObjectsEditor', () => {
  it('lists the starting items of a container and adds a row to the item list', async () => {
    rows = {
      Flags: '2', 'ItemObject\\Count': '2', 'ItemObject[0]': { value: '000C01:Patch.esp', ref: true }, 'ItemCount[0]': '3',
      'ItemObject[1]': { value: '000C02:Patch.esp', ref: true }, 'ItemCount[1]': '1',
    };
    const backend = install();
    await createOne('CONT', 'container');
    expect(backend.CreateRecord).toHaveBeenCalledWith('Patch.esp', 'CONT', { schema: true, editorId: 'NewObject' });
    fireEvent.click(screen.getByRole('tab', { name: 'Items' }));
    const second = within(screen.getByRole('group', { name: 'Item 2' }));
    expect((second.getByLabelText('Item 2 count') as HTMLInputElement).value).toBe('1');
    fireEvent.click(screen.getByRole('button', { name: 'Add item' }));
    await waitFor(() => expect(backend.AddElement).toHaveBeenCalledWith('Patch.esp', CREATED, 'CONT\\Items', 'Element'));
    fireEvent.click(screen.getByRole('button', { name: 'Remove item 1' }));
    await waitFor(() => expect(backend.RemoveElement).toHaveBeenCalledWith('Patch.esp', CREATED, 'CONT\\Items[0]'));
  });

  it('previews a flickering light in its colour and writes the radius with SetField', async () => {
    rows = { ColorRed: '255', ColorGreen: '128', ColorBlue: '0', Radius: '256', Flags: '8', FlickerPeriod: '0.5' };
    const backend = install();
    await createOne('LIGH', 'light');
    fireEvent.click(screen.getByRole('tab', { name: 'Light' }));
    const preview = screen.getByRole('group', { name: 'Light preview' });
    expect(within(preview).getByText('Flickers, rgb(255, 128, 0), reaches 256 units.')).toBeTruthy();
    const radius = screen.getByLabelText('Radius (units)') as HTMLInputElement;
    fireEvent.change(radius, { target: { value: '512' } });
    fireEvent.blur(radius);
    await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'LIGH\\Radius', '512'));
  });

  it('works out the light motion from its flags, with pulse before flicker', () => {
    expect(lightLook('0', '0', '0', '100', String(1 << 7 | 1 << 3), '2')).toMatchObject({ motion: 'pulse', period: 2 });
    expect(lightLook('300', '-4', 'x', '-1', '0', '0')).toEqual({ colour: 'rgb(255, 0, 0)', radius: 0, motion: 'steady', period: 1 });
  });

  it('lists the fragments bound to perk entry points and writes one by its entry ID', async () => {
    rows = { Description: 'Lets you pick locks with a word.' };
    const effects = {
      effects: [
        { type: 'ability', rank: 0, priority: 0 },
        { type: 'entry_point', rank: 0, priority: 1, entryPoint: 75, function: 0, parameters: { entryId: 1, buttonLabel: 'Charm' } },
        { type: 'entry_point', rank: 1, priority: 0, entryPoint: 75, function: 0, parameters: { entryId: 4 } },
      ],
      fragmentScript: 'PRKF_Co', fragments: [{ id: 1, script: 'PRKF_Co', function: 'Fragment_Entry_01' },
        { id: 9, script: 'PRKF_Co', function: 'Fragment_Entry_09' }],
    };
    const backend = install({
      GetPerkEffects: vi.fn(async () => JSON.stringify(effects)),
      SetPerkFragmentCode: vi.fn(async () => ({ script: 'PRKF_Co', function: 'Fragment_Entry_04', source: 'a', pex: 'b' })),
    });
    await createOne('PERK', 'perk');
    fireEvent.click(screen.getByRole('tab', { name: 'Fragments' }));
    const list = within(await screen.findByRole('list', { name: 'Attached fragments' }));
    expect(list.getByText('Effect 2, rank 1, entry point 75: Charm (entry ID 1): PRKF_Co · Fragment_Entry_01')).toBeTruthy();
    expect(list.getByText('Entry ID 9 (no longer on the perk): PRKF_Co · Fragment_Entry_09')).toBeTruthy();
    expect(screen.queryByLabelText('Fragment kmyQuest type')).toBeNull();
    expect((screen.getByLabelText('Fragment script name') as HTMLInputElement).value).toBe('PRKF_Co');
    fireEvent.change(screen.getByLabelText('Fragment'), { target: { value: '4' } });
    expect(screen.getByText('This adds Fragment_Entry_04 to the perk.')).toBeTruthy();
    fireEvent.change(screen.getByLabelText('Fragment output folder'), { target: { value: 'C:/out' } });
    fireEvent.change(screen.getByLabelText('Fragment imports folder'), { target: { value: 'C:/imports' } });
    fireEvent.change(screen.getByLabelText('Fragment code'), { target: { value: 'akTargetRef.Activate(akActor)' } });
    fireEvent.click(screen.getByRole('button', { name: 'Write fragment' }));
    await waitFor(() => expect(backend.SetPerkFragmentCode).toHaveBeenCalled());
    expect(backend.SetPerkFragmentCode.mock.calls[0]).toEqual(
      ['Patch.esp', CREATED, 4, 'PRKF_Co', 'C:/out', 'C:/imports', 'akTargetRef.Activate(akActor)']);
  });

  it('Detects: a link field on a base object screen offering the wrong record types in its picker', async () => {
    const linkTyped = OBJECT_TYPES.filter(type => type !== 'FLST');
    const schema = await loadSchema(linkTyped);
    for (const type of linkTyped) {
      for (const [base, targets] of schema.get(type)!.targets) {
        expect(LINK_TARGETS[type]?.[base], `${type}\\${base}`).toBe(targets.length <= 6 ? targets.join(',') : undefined);
      }
    }
  });
});
