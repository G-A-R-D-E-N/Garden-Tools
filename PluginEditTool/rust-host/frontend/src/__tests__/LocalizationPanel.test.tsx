import { describe, expect, it } from 'vitest';
import type { TranslationApplyRow, TranslationRowData } from '../core/backend';
import { effectiveTarget, isChanged, settledKeys, type Edits } from '../panels/record/translationModel';

const row = (key: string, source: string, target: string): TranslationRowData => ({
  key, formKey: '000800:Mod.esp', record: 'RACE', subrecord: 'FULL', index: 0, editorId: `Id${key}`,
  state: 'table', source, target, status: target ? 'translated' : 'untranslated',
});

describe('localization translation edits', () => {
  it('tracks pending edits and treats an edit back to the stored target as unchanged', () => {
    const target = row('a', 'Hello', 'Bonjour');
    const edits: Edits = { a: { source: 'Hello', target: 'Salut' } };
    expect(effectiveTarget(target, edits)).toBe('Salut');
    expect(isChanged(target, edits)).toBe(true);
    const reverted: Edits = { a: { source: 'Hello', target: 'Bonjour' } };
    expect(isChanged(target, reverted)).toBe(false);
    expect(effectiveTarget(target, {})).toBe('Bonjour');
  });

  it('settles only applied or unchanged rows whose returned target matches what was sent', () => {
    const sent: Edits = {
      applied: { source: 'A', target: 'Alpha' },
      unchanged: { source: 'B', target: 'Beta' },
      stale: { source: 'C', target: 'Gamma' },
      conflict: { source: 'D', target: 'Delta' },
    };
    const results: TranslationApplyRow[] = [
      { key: 'applied', source: 'A', target: 'Alpha', status: 'applied' },
      { key: 'unchanged', source: 'B', target: 'Beta', status: 'unchanged' },
      { key: 'stale', source: 'C', target: 'Edited elsewhere', status: 'applied' },
      { key: 'conflict', source: 'D', target: 'Delta', status: 'conflict' },
    ];
    expect([...settledKeys(results, sent)]).toEqual(['applied', 'unchanged']);
    expect(settledKeys(results, sent).has('stale')).toBe(false);
    expect(settledKeys(results, sent).has('conflict')).toBe(false);
  });
});
