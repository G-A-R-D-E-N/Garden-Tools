import { describe, expect, it } from 'vitest';
import type { DetectedLocation } from '../core/backend';
import { autoPathOf, resolveLocation } from '../shell/locationState';

const loc = (over: Partial<DetectedLocation> = {}): DetectedLocation => ({
  configured: '', detected: '', effective: '', exists: false, source: 'missing', ...over,
});

describe('workspace location state', () => {
  it('uses the detected path, or the effective path when only an auto location exists', () => {
    expect(autoPathOf(loc({ detected: 'C:/Game', effective: 'C:/Other' }))).toBe('C:/Game');
    expect(autoPathOf(loc({ detected: '', exists: true, configured: '', effective: 'C:/Game/Data' }))).toBe('C:/Game/Data');
    expect(autoPathOf(loc({ detected: '', exists: true, configured: 'C:/Custom', effective: 'C:/Custom' }))).toBe('');
  });

  it('resolves auto, custom and missing configurations for the settings form', () => {
    const game = loc({ detected: 'C:/Game', configured: 'C:/Custom', effective: 'C:/Custom', exists: true, source: 'auto' });
    expect(resolveLocation(undefined, '')).toBeNull();
    expect(resolveLocation(game, '')).toEqual({ kind: 'auto', autoPath: 'C:/Game' });
    expect(resolveLocation(game, 'C:/Game')).toEqual({ kind: 'auto', autoPath: 'C:/Game' });
    expect(resolveLocation(game, 'C:/Custom')).toEqual({ kind: 'custom', autoPath: 'C:/Game' });
    expect(resolveLocation(game, 'C:/New')).toEqual({ kind: 'custom', autoPath: 'C:/Game' });
    const gone = loc({ detected: '', configured: 'C:/Gone', exists: false, source: 'missing' });
    expect(resolveLocation(gone, 'C:/Gone')).toEqual({ kind: 'missing', autoPath: '' });
    expect(resolveLocation(loc(), ' ')).toEqual({ kind: 'missing', autoPath: '' });
  });
});
