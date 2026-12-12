import { describe, expect, it } from 'vitest';
import { rejectionMessage } from './rejectionMessage';

describe('rejectionMessage', () => {
  it('shows Error.message instead of serialised JSON (regression: "Unhandled Promise: {...}" banner)', () => {
    const text = rejectionMessage(new Error('Plugin not found'));
    expect(text).toBe('Unexpected error: Plugin not found');
    expect(text).not.toContain('{');
  });

  it('reads a backend error string from a plain object', () => {
    expect(rejectionMessage({ error: 'PluginHasPendingChanges' })).toBe('Unexpected error: PluginHasPendingChanges');
  });

  it('accepts a bare string reason', () => {
    expect(rejectionMessage('boom')).toBe('Unexpected error: boom');
  });

  it('never dumps raw JSON for unknown shapes (regression: raw object dump)', () => {
    const text = rejectionMessage({ code: 7, stack: 'x' });
    expect(text).not.toContain('{');
    expect(rejectionMessage(undefined)).toContain('log file');
  });
});
