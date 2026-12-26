export type Kind = 'gun' | 'laser';
type Setting = [key: string, label: string, radicleDefault: string];

export const SETTINGS: Record<Kind, Setting[]> = {
  gun: [
    ['shots', 'Shots per loop', '8'], ['pitchSemitones', 'Pitch variation (semitones)', '0.3'],
    ['gainDb', 'Level variation (dB)', '1'], ['jitterMs', 'Timing jitter (ms)', '2'],
    ['tailThresholdDb', 'Tail cut-off (dB)', '-60'], ['highpassHz', 'High-pass (Hz)', '0'],
    ['tiltDb', 'Tone tilt (dB)', '0'], ['bassDb', 'Bass boost (dB)', '0'],
    ['reflections', 'Reflections (0 to 1)', '0'], ['seed', 'Variation seed', '1'],
  ],
  laser: [
    ['loopSeconds', 'Loop length (s)', '2'], ['pitchSemitones', 'Pitch variation (semitones)', '0.3'],
    ['gainDb', 'Level variation (dB)', '0.5'], ['attackSeconds', 'Attack (s)', '0.15'],
    ['releaseSeconds', 'Release (s)', '0.3'], ['tailThresholdDb', 'Tail cut-off (dB)', '-40'],
    ['highpassHz', 'High-pass (Hz)', '0'], ['tiltDb', 'Tone tilt (dB)', '0'], ['seed', 'Variation seed', '1'],
  ],
};

export function parseRates(text: string): number[] | null {
  const parts = text.split(/[\s,;]+/).filter(Boolean);
  const rates = parts.map(Number);
  return rates.length && rates.every(r => Number.isFinite(r) && r >= 30 && r <= 3000) ? [...new Set(rates)] : null;
}

export function weaponParams(kind: Kind, values: Record<string, string>): Record<string, number> {
  const entries = SETTINGS[kind]
    .filter(([key]) => (values[key] ?? '').trim() !== '')
    .map(([key]) => [key, Number(values[key])] as const);
  return Object.fromEntries(entries);
}
