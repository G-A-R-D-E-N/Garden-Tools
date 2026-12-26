import { describe, expect, it } from 'vitest';
import type { ConflictFieldRow } from '../core/backend';
import {
  cellStatus, defaultExpanded, LEVEL_BADGES, resolveStatus, SEVERITY_SETS,
} from '../panels/record/recordStatus';

const row = (values: string[], extra: Partial<ConflictFieldRow> = {}): ConflictFieldRow => ({
  Field: 'F', DisplayLabel: 'Field', Level: 0, Values: values, Differs: false, Statuses: [],
  Severity: 'none', Kind: 'Value', Group: 'G', GroupLabel: 'Group', IsSummary: false,
  HasChildren: false, EditKind: 'Text', EnumOptions: null, RefType: null, RefTypes: null, ...extra,
});

describe('record conflict status', () => {
  it('classifies each plugin column against the winner', () => {
    const vals = ['A', '', 'B', 'B'];
    expect(cellStatus(vals, 0)).toBe('master');
    expect(cellStatus(vals, 1)).toBe('notdefined');
    expect(cellStatus(vals, 2)).toBe('override');
    expect(cellStatus(vals, 3)).toBe('win');
    expect(cellStatus(['A', 'B', 'C'], 1)).toBe('lose');
    expect(cellStatus(['X', 'X'], 1)).toBe('identical');
    expect(cellStatus(['', 'X', ''], 1)).toBe('only');
  });

  it('prefers explicit statuses, derives them otherwise, and hides summary rows by default', () => {
    expect(resolveStatus(row(['A', 'B'], { Statuses: ['critical', 'lose'] }), 0)).toBe('critical');
    expect(resolveStatus(row(['A', 'A']), 1)).toBe('identical');
    expect(defaultExpanded(row(['A'], { IsSummary: true }))).toBe(false);
    expect(defaultExpanded(row(['A'], { DisplayLabel: '[Header]' }))).toBe(false);
    expect(defaultExpanded(row(['A']))).toBe(true);
    expect(LEVEL_BADGES.critical.label).toBe('Critical');
    expect(SEVERITY_SETS.conflict.has('override')).toBe(false);
    expect(SEVERITY_SETS.override.has('override')).toBe(true);
  });
});
