import type { Snapshot } from '../record/recordModel';

const MEMBER = /^(.+?)(Time|Value|Red|Green|Blue|Alpha)$/;

export const isCurveBase = (base: string) => MEMBER.test(base);

interface Curve { prefix: string; keys: number[]; members: { suffix: string; base: string }[] }

export function curvesOf(snap: Snapshot): Curve[] {
  const found = new Map<string, Map<string, string>>();
  for (const field of snap.fields) {
    const hit = field.index === null ? null : MEMBER.exec(field.base);
    if (hit) found.set(hit[1], (found.get(hit[1]) ?? new Map()).set(hit[2], field.base));
  }
  return [...found].filter(([, members]) => members.has('Time')).map(([prefix, members]) => ({
    prefix,
    keys: snap.fields.filter(f => f.base === `${prefix}Time` && f.index !== null).map(f => f.index!).sort((a, b) => a - b),
    members: [...members].map(([suffix, base]) => ({ suffix, base })),
  }));
}
