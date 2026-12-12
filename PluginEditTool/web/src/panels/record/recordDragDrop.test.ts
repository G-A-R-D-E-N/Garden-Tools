import { afterEach, expect, it } from 'vitest';
import type { ConflictFieldRow, ConflictMatrix } from '../../core/backend';
import { canDropOn, canDropRecordOn, endCellDrag, endRecordDrag, planDrop, planRecordDrop, recordSignature, startCellDrag, startRecordDrag } from './recordDragDrop';

const row = (Field: string, Values: string[], extra: Partial<ConflictFieldRow> = {}): ConflictFieldRow => ({
  Field, Group: 'Semantic', DisplayLabel: Field, GroupLabel: '', Level: 0, Values, Differs: true, Statuses: [],
  Severity: 'conflict', Kind: 'Value', IsSummary: false, HasChildren: false, EditKind: 'Text', EnumOptions: null,
  RefType: null, RefTypes: null, Editable: [false, true, true], ...extra,
});

const struct = row('NPC_\\Attack', ['', '', ''], { HasChildren: true });
const matrix: ConflictMatrix = {
  FormKey: '000800:Master.esm', EditorID: 'T', Type: 'NPC_', Winner: 'Other.esp', Level: 'conflict',
  Plugins: ['Master.esm', 'Patch.esp', 'Other.esp'],
  Rows: [
    row('NPC_\\Full', ['A', 'B', 'C']),
    struct,
    row('NPC_\\Attack\\Damage', ['1', '9', '2'], { Level: 1 }),
    row('NPC_\\Attack\\Speed', ['1', '9', '9'], { Level: 1 }),
    row('NPC_\\Attack\\Name', ['x', '', 'y'], { Level: 1 }),
    row('NPC_\\Attack\\Blob', ['x', '<opaque/raw>', 'y'], { Level: 1 }),
    row('NPC_\\Attack\\Count', ['1', '3', '2'], { Level: 1 }),
    row('NPC_\\After', ['p', 'q', 'r']),
    row('Authoring\\ICON', ['a', 'b', '']),
  ],
};
const writable = [false, true, true];
const at = (i: number) => matrix.Rows[i];

afterEach(() => { endCellDrag(); endRecordDrag(); });

it('plans one SetField row for a differing leaf', () => {
  expect(planDrop(matrix, at(0), 1, 2, writable)).toEqual({ kind: 'fields', rows: [at(0)], missing: 0 });
});

it('refuses a drop onto a read-only plugin column and an empty or opaque source', () => {
  expect(planDrop(matrix, at(0), 1, 0, writable)).toMatchObject({ kind: 'refuse', reason: expect.stringContaining('read-only') });
  expect(planDrop(matrix, at(4), 1, 2, writable)).toMatchObject({ kind: 'refuse', reason: expect.stringContaining('empty') });
  expect(planDrop(matrix, at(5), 1, 2, writable)).toMatchObject({ kind: 'refuse', reason: expect.stringContaining('Opaque') });
});

it('plans a struct as its differing writable descendant leaves only', () => {
  const plan = planDrop(matrix, struct, 1, 2, writable);
  expect(plan).toEqual({ kind: 'fields', rows: [at(2)], missing: 0 });
  expect(planDrop(matrix, struct, 1, 0, writable).kind).toBe('refuse');
});

it('uses CopyElementToSelected for an Authoring subrecord and refuses an empty source', () => {
  expect(planDrop(matrix, at(8), 1, 2, writable)).toEqual({ kind: 'authoring' });
  expect(planDrop(matrix, at(8), 2, 1, writable).kind).toBe('refuse');
});

it('accepts a drop only on the same row in a different column', () => {
  expect(canDropOn('NPC_\\Full', 2)).toBe(false);
  startCellDrag({ field: 'NPC_\\Full', col: 1 });
  expect(canDropOn('NPC_\\Full', 2)).toBe(true);
  expect(canDropOn('NPC_\\Full', 1)).toBe(false);
  expect(canDropOn('NPC_\\After', 2)).toBe(false);
  endCellDrag();
  expect(canDropOn('NPC_\\Full', 2)).toBe(false);
});

const list = row('NPC_\\Perks', ['', '', ''], { HasChildren: true });
const listMatrix: ConflictMatrix = {
  ...matrix,
  Rows: [
    list,
    row('NPC_\\Perks\\[0]', ['A', 'B', 'C'], { Level: 1 }),
    row('NPC_\\Perks\\[1]', ['A', 'D', ''], { Level: 1, Editable: [false, true, false] }),
    row('NPC_\\Perks\\Note', ['', 'n', ''], { Level: 1, Editable: [false, true, false] }),
  ],
};

it('counts list entries the target lacks instead of planning writes that cannot land', () => {
  const plan = planDrop(listMatrix, list, 1, 2, writable);
  expect(plan).toEqual({ kind: 'fields', rows: [listMatrix.Rows[1], listMatrix.Rows[3]], missing: 1 });
  const onlyMissing = { ...listMatrix, Rows: [list, listMatrix.Rows[2]] };
  expect(planDrop(onlyMissing, list, 1, 2, writable)).toMatchObject({ kind: 'refuse', reason: expect.stringContaining('fewer list entries') });
});

const ref = row('NPC_\\Race', ['RaceA', 'RaceB', 'RaceC'], { EditKind: 'Ref', Kind: 'FormID', RefTypes: 'RACE' });
const ghoul = { path: 'Mod.esp\\RACE (1)\\Ghoul [RACE:000900]', key: 'Ghoul [RACE:000900]' };

it('plans a record drop onto a writable FormID field and refuses read-only columns, other fields and wrong types', () => {
  expect(canDropRecordOn(ref)).toBe(false);
  startRecordDrag(ghoul);
  expect([canDropRecordOn(ref), canDropRecordOn(at(0)), canDropRecordOn({ ...ref, HasChildren: true })]).toEqual([true, false, false]);
  const m = { ...matrix, Rows: [ref] };
  expect(planRecordDrop(m, ref, 2, writable, ghoul)).toEqual({ kind: 'ref' });
  expect(planRecordDrop(m, ref, 0, writable, ghoul)).toMatchObject({ kind: 'refuse', reason: expect.stringContaining('Master.esm is read-only') });
  expect(planRecordDrop(m, at(0), 2, writable, ghoul)).toMatchObject({ kind: 'refuse', reason: expect.stringContaining('Only a FormID field') });
  expect(planRecordDrop(m, ref, 2, writable, { path: 'x', key: 'Raider [NPC_:000800]' }))
    .toMatchObject({ kind: 'refuse', reason: expect.stringContaining('takes RACE records, not NPC_') });
  expect(planRecordDrop(m, { ...ref, RefTypes: null }, 2, writable, { path: 'x', key: 'Raider [NPC_:000800]' })).toEqual({ kind: 'ref' });
  expect([recordSignature(ghoul.key), recordSignature('No signature')]).toEqual(['RACE', null]);
});
