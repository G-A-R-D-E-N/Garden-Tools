import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import RaceEditor from './RaceEditor';
import ObjectsEditor from './ObjectsEditor';
import { OBJECT_TYPES } from './objects/objectData';
import { ENV_TYPES } from './environment/environmentData';
import { SOUND_TYPES } from './sound/soundData';
import { NODE_TYPES } from './storymanager/storyModel';
import { TEXT_TYPES } from './text/textData';
import { matrixJson, stubRecordBackend, type RowSpec } from './record/recordTestHarness';
import { isRequiredLink, LINK_TARGETS, REQUIRED_LINKS } from './record/linkTargets';
import { OTHER_SECTION, placeFields } from './record/recordModel';
import { loadSchema } from './record/schemaFixture';
import { RACE_HINTS, RACE_SECTIONS } from './race/raceData';

describe('RaceEditor', () => {
  const RACE = '000B00:Patch.esp';
  const HEAD_PART = '000C00:Patch.esp';

  function install() {
    return stubRecordBackend({
      CreateRecord: vi.fn(async () => JSON.stringify({ formKey: RACE })),
      AddElement: vi.fn(async () => 'ok'),
      AddLinkedElement: vi.fn(async () => 'ok'),
      RemoveElement: vi.fn(async () => 'ok'),
      InsertFormLinkListElement: vi.fn(async () => 'ok'),
      RemoveFormLinkListElement: vi.fn(async () => 'ok'),
      SearchRecords: async () => JSON.stringify([{ FormKey: HEAD_PART, EditorID: 'NewEyes', Type: 'HDPT', Plugin: 'Patch.esp' }]),
      GetConflictMatrix: async () => {
        const matrix = JSON.parse(matrixJson('RACE', RACE, 'Patch.esp', 'MyRace', {
          MaleHeight: '1', HeadPartNumber: '1', TintLayerName: 'Freckles', 'TintLayerSlot[0]': '1', 'TintLayerName[0]': 'Freckles', MovementOverrideLeftWalk: '10',
          'HeadParts[0]': { value: '000C01:Patch.esp', ref: true }, SkeletalModelPath: 'Actors\\Character\\skeleton.nif',
        }));
        matrix.Rows.push({ Field: 'RACE\\HeadParts\\Count', Values: ['1'], Editable: [false], EditKind: 'Text', Group: 'Semantic' });
        return JSON.stringify(matrix);
      },
    });
  }

  afterEach(cleanup);

  async function openRace() {
    render(<RaceEditor onBack={() => undefined} />);
    fireEvent.change(screen.getByLabelText('New race editor ID'), { target: { value: 'MyRace' } });
    await waitFor(() => expect((screen.getByLabelText('Create race in plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
    fireEvent.click(screen.getByRole('button', { name: 'New race' }));
    await screen.findByText(/Editing MyRace/);
  }

  describe('RaceEditor', () => {
    it('splits a race into tabs for skeleton, body, tints, head, movement and overrides', async () => {
      install();
      await openRace();
      for (const name of ['Skeleton and behaviour', 'Body', 'Tint templates', 'Head and face', 'Movement overrides']) {
        expect(screen.getByRole('tab', { name })).toBeTruthy();
      }
      expect(screen.queryByRole('tab', { name: 'Other' })).toBeNull();
    });

    it('edits a skeleton path with SetField', async () => {
      const backend = install();
      await openRace();
      fireEvent.click(screen.getByRole('tab', { name: 'Skeleton and behaviour' }));
      const input = screen.getByLabelText('Skeletal Model Path');
      fireEvent.change(input, { target: { value: 'Actors\\Other\\skeleton.nif' } });
      fireEvent.blur(input);
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', RACE, 'RACE\\SkeletalModelPath', 'Actors\\Other\\skeleton.nif'));
    });

    it('keeps the head part count read-only and edits the list with insert and remove', async () => {
      const backend = install();
      await openRace();
      fireEvent.click(screen.getByRole('tab', { name: 'Head and face' }));
      expect((screen.getByLabelText('Head Part Number') as HTMLInputElement).disabled).toBe(true);
      fireEvent.click(screen.getByRole('button', { name: 'Add to Head parts' }));
      fireEvent.click(await screen.findByText(HEAD_PART));
      await waitFor(() => expect(backend.InsertFormLinkListElement).toHaveBeenCalledWith('Patch.esp', RACE, 'RACE\\HeadParts', 1, HEAD_PART));
      fireEvent.click(screen.getByRole('button', { name: 'Remove Head parts 1' }));
      await waitFor(() => expect(backend.RemoveFormLinkListElement).toHaveBeenCalledWith('Patch.esp', RACE, 'RACE\\HeadParts', 0));
    });

    it('adds and removes whole tint layers', async () => {
      const backend = install();
      await openRace();
      fireEvent.click(screen.getByRole('tab', { name: 'Tint templates' }));
      expect(screen.getByText('Layer 1: Freckles')).toBeTruthy();
      fireEvent.click(screen.getByRole('button', { name: 'Add tint layer' }));
      await waitFor(() => expect(backend.AddElement).toHaveBeenCalledWith('Patch.esp', RACE, 'RACE\\TintLayerOption', 'Struct'));
      fireEvent.click(screen.getByRole('button', { name: 'Remove tint layer 1' }));
      await waitFor(() => expect(backend.RemoveElement).toHaveBeenCalledWith('Patch.esp', RACE, 'RACE\\TintLayerOption[0]'));
    });

    async function openEffects(effects = ['000D00:Patch.esp']) {
      const backend = install();
      backend.GetConflictMatrix = vi.fn(async () => {
        const matrix = JSON.parse(matrixJson('RACE', RACE, 'Patch.esp', 'MyRace',
          Object.fromEntries(effects.map((value, i) => [`ActorEffects[${i}]`, { value, ref: true }]))));
        matrix.Rows.push({ Field: 'RACE\\ActorEffects\\Count', Values: [String(effects.length)], Editable: [false], EditKind: 'Text', Group: 'Semantic' });
        return JSON.stringify(matrix);
      });
      await openRace();
      fireEvent.click(screen.getByRole('tab', { name: 'Actor effects' }));
      return backend;
    }

    async function addEffect() {
      fireEvent.click(screen.getByRole('button', { name: 'Add actor effect' }));
      fireEvent.click(await screen.findByText(HEAD_PART));
    }

    it('lists actor effects and changes, adds and removes them through the spell group', async () => {
      const backend = await openEffects();
      expect(screen.getByRole('group', { name: 'Actor effect 1' })).toBeTruthy();
      fireEvent.click(screen.getByRole('button', { name: 'Choose Actor effect 1 spell' }));
      fireEvent.click(await screen.findByText(HEAD_PART));
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', RACE, 'RACE\\ActorEffects[0]', HEAD_PART));
      expect(screen.queryByText(/Pick a record/)).toBeNull();
      await addEffect();
      await waitFor(() => expect(backend.AddLinkedElement).toHaveBeenCalledWith(
        'Patch.esp', RACE, 'RACE\\Spells', 'Element', 'RACE\\ActorEffects', 1, HEAD_PART));
      expect(backend.AddElement).not.toHaveBeenCalled();
      expect(backend.SetField).toHaveBeenCalledTimes(1);
      const remove = screen.getByRole('button', { name: 'Remove actor effect 1' }) as HTMLButtonElement;
      await waitFor(() => expect(remove.disabled).toBe(false));
      fireEvent.click(remove);
      await waitFor(() => expect(backend.RemoveElement).toHaveBeenCalledWith('Patch.esp', RACE, 'RACE\\Spells[0]'));
    });

    it('adds no actor effect until a spell is picked, and none when the picker is closed', async () => {
      const backend = await openEffects();
      fireEvent.click(screen.getByRole('button', { name: 'Add actor effect' }));
      expect(screen.getByText(/Pick a record/)).toBeTruthy();
      expect(backend.AddLinkedElement).not.toHaveBeenCalled();
      fireEvent.click(screen.getByTitle('Close'));
      expect(screen.queryByText(/Pick a record/)).toBeNull();
      expect(backend.AddLinkedElement).not.toHaveBeenCalled();
      expect(backend.AddElement).not.toHaveBeenCalled();
      expect(backend.SetField).not.toHaveBeenCalled();
    });

    it('leaves nothing to undo after adding an actor effect', async () => {
      const effects = ['000D00:Patch.esp'];
      const backend = await openEffects(effects);
      backend.AddLinkedElement.mockImplementation(async (...args: unknown[]) => { effects[Number(args[5])] = String(args[6]); return 'ok'; });
      await addEffect();
      expect(await screen.findByRole('group', { name: 'Actor effect 2' })).toBeTruthy();
      const add = screen.getByRole('button', { name: 'Add actor effect' }) as HTMLButtonElement;
      await waitFor(() => expect(add.disabled).toBe(false));
      expect(effects[1]).toBe(HEAD_PART);
      expect((screen.getByRole('button', { name: 'Undo' }) as HTMLButtonElement).disabled).toBe(true);
    });

    it('sends a refused pick as one call, with no element to take out afterwards', async () => {
      const backend = await openEffects();
      backend.AddLinkedElement.mockRejectedValueOnce(new Error('Spell refused'));
      await addEffect();
      expect((await screen.findByRole('alert')).textContent).toContain('Spell refused');
      expect(backend.AddElement).not.toHaveBeenCalled();
      expect(backend.SetField).not.toHaveBeenCalled();
      expect(backend.RemoveElement).not.toHaveBeenCalled();
    });

    it('writes the picked spell after effects added since the screen was loaded', async () => {
      const effects = ['000D00:Patch.esp'];
      const backend = await openEffects(effects);
      effects.push('000E00:Patch.esp');
      await addEffect();
      await waitFor(() => expect(backend.AddLinkedElement).toHaveBeenCalledWith(
        'Patch.esp', RACE, 'RACE\\Spells', 'Element', 'RACE\\ActorEffects', 2, HEAD_PART));
      expect(backend.AddLinkedElement).toHaveBeenCalledTimes(1);
    });

    it('offers no Clear on an actor effect, which cannot be NULL', async () => {
      await openEffects();
      expect(screen.getByRole('button', { name: 'Choose Actor effect 1 spell' })).toBeTruthy();
      expect(screen.queryByRole('button', { name: 'Clear Actor effect 1 spell' })).toBeNull();
    });

    it('creates a race with the schema payload', async () => {
      const backend = install();
      await openRace();
      expect(backend.CreateRecord).toHaveBeenCalledWith('Patch.esp', 'RACE', { schema: true, editorId: 'MyRace' });
    });
  });
});

describe('raceData', () => {
  describe('race layout', () => {
    it('places every schema field in a named section', async () => {
      const schema = (await loadSchema(['RACE'])).get('RACE')!;
      const placed = placeFields(schema.bases, RACE_SECTIONS);
      expect(placed.get(OTHER_SECTION)).toEqual([]);
    });

    it('keeps the tint, movement and head groups where a modder looks for them', () => {
      const placed = placeFields(
        ['TintLayerName', 'TintTemplateColor', 'MovementType', 'MovementOverrideLeftWalk', 'HeadParts', 'MaleHairColors', 'SkeletalModelPath', 'AttackRace', 'AttackDamageMult'],
        RACE_SECTIONS);
      expect(placed.get('tints')).toEqual(['TintLayerName', 'TintTemplateColor']);
      expect(placed.get('movement')).toEqual(['MovementType']);
      expect(placed.get('overrides')).toEqual(['MovementOverrideLeftWalk']);
      expect(placed.get('head')).toEqual(['HeadParts', 'MaleHairColors']);
      expect(placed.get('skeleton')).toEqual(['SkeletalModelPath']);
      expect(placed.get('general')).toEqual(['AttackRace']);
      expect(placed.get('combat')).toEqual(['AttackDamageMult']);
    });

    it('lists every repeated link field as a list and names only schema fields', async () => {
      const schema = (await loadSchema(['RACE'])).get('RACE')!;
      const known = new Set(schema.bases);
      expect(Object.keys(RACE_HINTS).filter(base => !known.has(base))).toEqual([]);
      const lists = Object.entries(RACE_HINTS).filter(([, h]) => h.list).map(([base]) => base).sort();
      expect(lists).toEqual(['AttachParentSlots', 'FemaleFaceDetails', 'FemaleHairColors', 'FemalePresets', 'HeadParts', 'MaleFaceDetails', 'MaleHairColors', 'MalePresets']);
    });

    it('link target table agrees with the schema', async () => {
      const schema = (await loadSchema(['RACE'])).get('RACE')!;
      const expected = [...schema.targets].filter(([, targets]) => targets.length <= 6).map(([base, targets]) => [base, targets.join(',')]);
      expect(expected.length).toBeGreaterThan(0);
      expect(LINK_TARGETS.RACE).toEqual(Object.fromEntries(expected));
    });
  });
});

describe('required links on record screens', () => {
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
      AddLinkedElement: vi.fn(async () => 'ok'),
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

  it('clears a container item, which may be NULL, by writing an empty value', async () => {
    rows = { 'ItemObject\\Count': '1', 'ItemObject[0]': { value: '000C01:Patch.esp', ref: true }, 'ItemCount[0]': '3' };
    const backend = install();
    await createOne('CONT', 'container');
    fireEvent.click(screen.getByRole('tab', { name: 'Items' }));
    fireEvent.click(screen.getByRole('button', { name: 'Clear Item 1 item' }));
    await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'CONT\\ItemObject[0]', ''));
  });

  it.each([
    ['ALCH', 'aid item', 'Effects', 'effect', 'EffectBaseEffect', 'magic effect'],
    ['MISC', 'misc item', 'Components', 'component', 'ComponentObject', 'component'],
  ])('%s asks for the link before adding a row and writes it into the new row', async (kind, name, list, noun, base, column) => {
    rows = { [`${base}\\Count`]: '1', [`${base}[0]`]: { value: '000C01:Patch.esp', ref: true } };
    const picked = '000C02:Patch.esp';
    const backend = install({
      SearchRecords: vi.fn(async () => JSON.stringify([{ FormKey: picked, EditorID: 'Picked', Type: 'MISC', Plugin: 'Patch.esp' }])),
    });
    await createOne(kind, name);
    fireEvent.click(screen.getByRole('tab', { name: list }));
    expect(screen.getByRole('button', { name: `Choose ${list.slice(0, -1)} 1 ${column}` })).toBeTruthy();
    expect(screen.queryByRole('button', { name: `Clear ${list.slice(0, -1)} 1 ${column}` })).toBeNull();
    fireEvent.click(screen.getByRole('button', { name: `Add ${noun}` }));
    expect(backend.AddLinkedElement).not.toHaveBeenCalled();
    fireEvent.click(await screen.findByText(picked));
    await waitFor(() => expect(backend.AddLinkedElement).toHaveBeenCalledWith(
      'Patch.esp', CREATED, `${kind}\\${list}`, 'Element', `${kind}\\${base}`, 1, picked));
    expect(backend.AddElement).not.toHaveBeenCalled();
    expect(backend.SetField).not.toHaveBeenCalled();
  });

  it('adds nothing when the list has an unreadable entry and so no count', async () => {
    rows = { 'EffectBaseEffect[0]': { value: '000C01:Patch.esp', ref: true }, 'EffectBaseEffect[1]': { value: '<opaque>', ref: true } };
    const backend = install({
      SearchRecords: vi.fn(async () => JSON.stringify([{ FormKey: '000C02:Patch.esp', EditorID: 'Picked', Type: 'MGEF', Plugin: 'Patch.esp' }])),
    });
    await createOne('ALCH', 'aid item');
    fireEvent.click(screen.getByRole('tab', { name: 'Effects' }));
    fireEvent.click(screen.getByRole('button', { name: 'Add effect' }));
    fireEvent.click(await screen.findByText('000C02:Patch.esp'));
    await screen.findByText(/cannot be read, so nothing was added/);
    expect(backend.AddLinkedElement).not.toHaveBeenCalled();
    expect(backend.AddElement).not.toHaveBeenCalled();
    expect(backend.SetField).not.toHaveBeenCalled();
  });

  it('Detects: a Clear button or a blank new row offered for a link the schema does not allow to be NULL', async () => {
    const types = [...new Set([
      ...OBJECT_TYPES, ...ENV_TYPES, ...SOUND_TYPES, ...NODE_TYPES, ...TEXT_TYPES, 'RACE', 'FURN', 'PACK', 'LCTN', 'MSWP', 'IDLE',
    ])];
    const schema = await loadSchema(types);
    for (const type of types) {
      const { required } = schema.get(type)!;
      expect(required.filter(base => !isRequiredLink(type, base)), type).toEqual([]);
      expect([...REQUIRED_LINKS[type] ?? []].sort(), type).toEqual(required.filter(base => base !== 'Keywords').sort());
    }
  });
});
