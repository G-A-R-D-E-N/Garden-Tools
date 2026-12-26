import { describe, expect, it } from 'vitest';
import type { ConflictFieldRow } from '../../core/backend';
import {
  blankOverride, buildSections, isEmptyValue, pluginWritable, prettyLabel, readOnlyReason, sectionOf,
} from './recordFieldGroups';

const row = (Field: string, Values: string[], extra: Partial<ConflictFieldRow> = {}): ConflictFieldRow => ({
  Field, Group: 'Semantic', DisplayLabel: Field, GroupLabel: '', Level: 0, Values,
  Differs: Values.some(v => v !== Values[0]), Statuses: [], Severity: 'none', Kind: 'Value',
  IsSummary: false, HasChildren: false, EditKind: 'Text', EnumOptions: null, RefType: null, RefTypes: null, ...extra,
});

describe('prettyLabel', () => {
  it('strips the record signature and spaces camel case per path segment', () => {
    expect(prettyLabel('NPC_\\CalcMinLevel')).toBe('Calc Min Level');
    expect(prettyLabel('NPC_\\Full')).toBe('Full Name');
    expect(prettyLabel('WEAP\\EDID')).toBe('Editor ID');
    expect(prettyLabel('NPC_\\AIData\\Aggression')).toBe('AI Data / Aggression');
    expect(prettyLabel('ARMO\\Keywords[3]')).toBe('Keywords[3]');
    expect(prettyLabel('Authoring\\DATA')).toBe('Authoring / DATA');
  });
});

describe('isEmptyValue', () => {
  it('treats blank, zero and none as empty but keeps real values', () => {
    for (const v of ['', ' ', '0', '-0', '0.000', 'None', undefined]) expect(isEmptyValue(v)).toBe(true);
    for (const v of ['0.5', '10', 'Bandit', '000800:Fallout4.esm']) expect(isEmptyValue(v)).toBe(false);
  });
});

describe('buildSections', () => {
  it('orders semantic sections, counts conflicts and drops authoring rows', () => {
    const sections = buildSections([
      row('NPC_\\AttackDamage', ['0', '0']),
      row('NPC_\\CalcMinLevel', ['1', '5']),
      row('NPC_\\Full', ['Raider', 'Raider']),
      row('NPC_\\Race', ['000001:A.esm', '000002:A.esm'], { Kind: 'FormID' }),
      row('NPC_\\Unmapped', ['x', 'x']),
      row('Authoring\\DATA', ['present']),
    ]);
    expect(sections.map(s => s.id)).toEqual(['identity', 'stats', 'attacks', 'links', 'other']);
    expect(sections.find(s => s.id === 'stats')?.conflicts).toBe(1);
    expect(sections.find(s => s.id === 'attacks')?.allEmpty).toBe(true);
    expect(sections.find(s => s.id === 'identity')?.allEmpty).toBe(false);
    expect(sections.flatMap(s => s.rows).some(r => r.Field.startsWith('Authoring'))).toBe(false);
  });

  it('routes keyword and sound paths by their first segment', () => {
    expect(sectionOf(row('NPC_\\Keywords\\Value', ['1'])).id).toBe('keywords');
    expect(sectionOf(row('NPC_\\SoundLevel', ['1'])).id).toBe('sounds');
  });
});

describe('blankOverride', () => {
  it('flags a winning blank that hides an earlier value and points at the nearest source', () => {
    expect(blankOverride(row('NPC_\\ShortName', ['Old', 'Bandit', '', '']), 3)).toEqual({ col: 1, value: 'Bandit' });
    expect(blankOverride(row('NPC_\\Race', ['000001:A.esm', 'NONE'], { Kind: 'FormID' }), 1))
      .toEqual({ col: 0, value: '000001:A.esm' });
  });

  it('ignores masters, opaque sources, raw rows and flag rows that read none', () => {
    expect(blankOverride(row('NPC_\\ShortName', ['']), 0)).toBeNull();
    expect(blankOverride(row('NPC_\\ShortName', ['Bandit', 'Bandit']), 1)).toBeNull();
    expect(blankOverride(row('NPC_\\Description', ['<opaque/localized>', '']), 1)).toBeNull();
    expect(blankOverride(row('DATA', ['00 01', ''], { Group: 'Raw' }), 1)).toBeNull();
    expect(blankOverride(row('NPC_\\Flags', ['3', 'none'], { Presentation: { kind: 'flags', names: [] } }), 1)).toBeNull();
  });
});

describe('readOnlyReason and pluginWritable', () => {
  it('explains localized, opaque, count and read-only plugin cells', () => {
    expect(readOnlyReason(row('NPC_\\Full', ['<opaque/localized>']), 0, 'A.esm', true)?.kind).toBe('localized');
    expect(readOnlyReason(row('NPC_\\Data', ['<opaque>']), 0, 'A.esm', true)?.kind).toBe('opaque');
    expect(readOnlyReason(row('NPC_\\Keywords\\Count', ['2']), 0, 'A.esm', true)?.kind).toBe('count');
    expect(readOnlyReason(row('Authoring\\DATA', ['present']), 0, 'A.esm', true)?.kind).toBe('structural');
    expect(readOnlyReason(row('NPC_\\Full', ['Raider']), 0, 'Fallout4.esm', false)?.text).toContain('Fallout4.esm is read-only');
    expect(readOnlyReason(row('NPC_\\Full', ['Raider']), 0, 'Patch.esp', true)).toBeNull();
  });

  it('keeps an unset cell in a writable plugin editable', () => {
    const rows = [row('NPC_\\Full', ['Raider', 'Boss'], { Editable: [false, true] }), row('NPC_\\ShortName', ['Bandit', ''], { Editable: [false, false] })];
    expect([pluginWritable(rows, 0), pluginWritable(rows, 1)]).toEqual([false, true]);
    expect(readOnlyReason(rows[1], 1, 'Patch.esp', true)).toBeNull();
    expect(pluginWritable([row('NPC_\\Full', ['Raider'])], 0)).toBe(true);
  });
});
