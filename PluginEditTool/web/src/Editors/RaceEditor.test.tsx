import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import RaceEditor from './RaceEditor';
import { matrixJson, stubRecordBackend } from './record/recordTestHarness';
import { LINK_TARGETS } from './record/linkTargets';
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
      for (const [base, targets] of schema.targets) {
        expect(LINK_TARGETS.RACE?.[base], `RACE\\${base}`).toBe(targets.length <= 6 ? targets.join(',') : undefined);
      }
    });
  });
});
