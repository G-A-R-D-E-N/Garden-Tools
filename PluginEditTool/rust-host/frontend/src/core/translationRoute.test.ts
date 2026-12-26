import { expect, it } from 'vitest';
import { resolveCompatCall } from './rpcCompatRoutes';

it('sends the translation calls to the host', () => {
  for (const method of ['TranslationCollect', 'TranslationApply', 'TranslationDictionaryBuild']) {
    expect(resolveCompatCall('strings', method, ['a.esp', 'en'])).not.toMatchObject({ kind: 'unported' });
  }
});
