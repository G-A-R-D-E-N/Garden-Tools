import type { DetectedLocation } from '../core/backend';

export type LocationState = { kind: 'auto' | 'custom' | 'missing'; autoPath: string };

export function autoPathOf(loc: DetectedLocation): string {
  if (loc.source === 'bundled') return '';
  return loc.detected || (loc.exists && !loc.configured ? loc.effective : '');
}

export function resolveLocation(loc: DetectedLocation | undefined, value: string): LocationState | null {
  if (!loc) return null;
  const v = value.trim();
  const autoPath = autoPathOf(loc);
  if (!v) return { kind: autoPath || loc.source === 'bundled' ? 'auto' : 'missing', autoPath };
  if (v === loc.detected) return { kind: 'auto', autoPath };
  if (v === loc.configured) return { kind: loc.exists ? 'custom' : 'missing', autoPath };
  return { kind: 'custom', autoPath };
}
