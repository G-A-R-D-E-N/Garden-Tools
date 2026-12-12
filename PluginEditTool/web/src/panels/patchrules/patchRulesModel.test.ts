import { beforeEach, describe, expect, it } from 'vitest';
import {
  blankAction, blankRule, blankRuleSet, fromRuleSetJson, loadSavedSets, parsePreview, ruleProblem, splitList,
  storeSavedSets, toRuleSetJson,
} from './patchRulesModel';

beforeEach(() => localStorage.clear());

describe('patch rule set JSON', () => {
  it('writes the file format Radicle parses and reads it back unchanged', () => {
    const rule = {
      ...blankRule(), name: 'Heavier guns', types: 'weap, armo', plugins: 'Mod.esp', editorIdRegex: '^Laser',
      conditions: [{ field: 'WEAP\\Value', op: '>' as const, value: '50' }],
      actions: [{ ...blankAction('multiply'), field: 'WEAP\\BaseDamage', value: '1.5' }],
    };
    const text = toRuleSetJson({ name: 'Set', rules: [rule] });
    const json = JSON.parse(text) as { version: number; rules: Array<{ filter: { types: string[]; conditions: unknown[] } }> };
    expect(json.version).toBe(1);
    expect(json.rules[0].filter.types).toEqual(['WEAP', 'ARMO']);
    expect(json.rules[0].filter.conditions).toEqual([{ field: 'WEAP\\Value', op: '>', value: '50' }]);

    const back = fromRuleSetJson(text);
    expect(back.rules[0].types).toBe('WEAP, ARMO');
    expect(back.rules[0].actions[0]).toMatchObject({ kind: 'multiply', field: 'WEAP\\BaseDamage', value: '1.5' });
    expect(toRuleSetJson(back)).toBe(text);
  });

  it('refuses a file with no rules array and falls back on unknown kinds', () => {
    expect(() => fromRuleSetJson('{"name":"x"}')).toThrow(/rules/);
    const lenient = fromRuleSetJson('{"rules":[{"actions":[{"kind":"explode"}]}]}');
    expect(lenient.rules[0].actions[0].kind).toBe('multiply');
  });

  it('keeps saved sets across a reload and ignores a corrupt store', () => {
    storeSavedSets([blankRuleSet()]);
    expect(loadSavedSets()).toHaveLength(1);
    localStorage.setItem('fo4ide.patchRules.sets', 'not json');
    expect(loadSavedSets()).toEqual([]);
  });
});

describe('patch rule helpers', () => {
  it('splits comma and newline lists', () => {
    expect(splitList('WEAP, ARMO\n AMMO ,')).toEqual(['WEAP', 'ARMO', 'AMMO']);
  });

  it('asks for a record type before previewing', () => {
    expect(ruleProblem(blankRuleSet())).toMatch(/record type/);
    const ready = { name: 'x', rules: [{ ...blankRule(), types: 'WEAP' }] };
    expect(ruleProblem(ready)).toBeNull();
  });

  it('parses the preview answer and rejects a malformed one', () => {
    const preview = parsePreview(JSON.stringify({ changeCount: 1, recordsMatched: 1, rows: [{ formKey: '1:A.esp', newValue: '2' }] }));
    expect(preview.rows).toHaveLength(1);
    expect(preview.truncated).toBe(false);
    expect(() => parsePreview('{}')).toThrow(/Unexpected/);
  });
});
