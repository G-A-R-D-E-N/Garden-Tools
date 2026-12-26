import { describe, expect, it } from 'vitest';
import { bridgeErrorText, errorMessage, errorText, saveFailureText, saveReplyText } from './errors';

const oldErrorText = (e: unknown) => (e as { message?: string } | null)?.message || String(e);

describe('errorText', () => {
  it.each([
    new Error('boom'),
    { message: 'host said no' },
    { message: '' },
    { code: 7 },
    'bare string',
    null,
    undefined,
    42,
  ])('matches the old recordActions helper for %o', (e) => {
    expect(errorText(e)).toBe(oldErrorText(e));
  });

  it('returns undefined when there is no message', () => {
    expect(errorMessage({})).toBeUndefined();
    expect(errorMessage(null)).toBeUndefined();
  });
});

describe('bridgeErrorText', () => {
  it.each([
    ['updater.Check: NoUpdateFeed: No update feed is available', 'No update feed is available'],
    ['updater.Check: Could not reach the feed: timed out', 'Could not reach the feed: timed out'],
    ['updater.Check: HTTP 500 Internal Server Error', 'HTTP 500 Internal Server Error'],
    ['No update feed is available; check the Nexus page', 'No update feed is available; check the Nexus page'],
    ['PluginHasPendingChanges: MyPatch.esp', 'PluginHasPendingChanges: MyPatch.esp'],
  ])('strips only the target.method and error-type prefix from %j', (raw, shown) => {
    expect(bridgeErrorText(new Error(raw))).toBe(shown);
  });
});

describe('saveReplyText', () => {
  it('turns the backend save reply into a sentence', () => {
    expect(saveReplyText('{"ok":true,"plugin":"A.esp","path":"C:\\\\x\\\\A.esp"}')).toBe('Saved A.esp to C:\\x\\A.esp.');
    expect(saveReplyText('{"ok":true,"plugin":"A.esp","pending":false}')).toBe('Nothing to save in A.esp.');
    expect(saveReplyText('Saved.')).toBe('Saved.');
  });
});

describe('saveFailureText', () => {
  it('passes a saved reply whose plugin or warning mentions a failure', () => {
    expect(saveFailureText('{"ok":true,"plugin":"ErrorFix.esp","envRefreshWarning":"load failed"}')).toBeNull();
    expect(saveFailureText('Saved.')).toBeNull();
    expect(saveFailureText('Error: disk full')).toBe('Error: disk full');
    expect(saveFailureText('{"ok":false}')).toBe('{"ok":false}');
  });
});
