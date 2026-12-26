import { beforeEach, describe, expect, it, vi } from 'vitest';
import { LINK_TARGETS } from '../record/linkTargets';
import { OTHER_SECTION, placeFields } from '../record/recordModel';
import { loadSchema } from '../record/schemaFixture';
import { SOUND_LAYOUTS, SOUND_TYPES } from './soundData';

const debug = vi.hoisted(() => ({ startRun: vi.fn(), loadStatus: vi.fn() }));
vi.mock('../../panels/debug/debugTools', () => debug);

import { formatWarnings, inspectSound, judge, nameWarnings, parseSoundSummary } from './soundFormat';

const diag = (status: string, value: string | null, detail = '') =>
  ({ id: 'audio.inspect', title: 't', status, evidence: [], left: value === null ? null : { label: 'decoded', source: 's', value }, right: null, diffs: [], detail, durationMs: 1, outputs: [] });

beforeEach(() => { debug.startRun.mockReset(); debug.loadStatus.mockReset(); });

describe('sound format rules', () => {
  it('reads the decoder summary line', () => {
    expect(parseSoundSummary('wav, 44100 Hz, 2 channel(s), 16 bit')).toEqual({ container: 'wav', sampleRate: 44100, channels: 2, bits: 16 });
    expect(parseSoundSummary('nonsense')).toBeNull();
  });

  it('accepts 44.1 and 48 kHz 16-bit and warns on other rates and bit depths', () => {
    expect(formatWarnings({ container: 'wav', sampleRate: 44100, channels: 1, bits: 16 })).toEqual([]);
    expect(formatWarnings({ container: 'wav', sampleRate: 48000, channels: 1, bits: 16 })).toEqual([]);
    expect(formatWarnings({ container: 'wav', sampleRate: 32000, channels: 1, bits: 16 })).toHaveLength(1);
    expect(formatWarnings({ container: 'wav', sampleRate: 44100, channels: 1, bits: 8 })).toHaveLength(1);
    expect(formatWarnings({ container: 'wav', sampleRate: 22050, channels: 1, bits: 8 })).toHaveLength(2);
  });

  it('does not judge the bit depth of an xwm file, which always decodes to 16-bit', () => {
    expect(formatWarnings({ container: 'xwma', sampleRate: 44100, channels: 2, bits: 8 })).toEqual([]);
  });

  it('warns when the name is not a wav or xwm file', () => {
    expect(nameWarnings('Sound\\fx\\a.WAV')).toEqual([]);
    expect(nameWarnings('Sound\\fx\\a.xwm')).toEqual([]);
    expect(nameWarnings('Sound\\fx\\a.mp3')).toHaveLength(1);
    expect(judge('a.ogg', { container: 'wav', sampleRate: 44100, channels: 1, bits: 16 }).state).toBe('warn');
  });
});

describe('inspectSound', () => {
  it('waits for the run to finish and judges the decoded file', async () => {
    debug.startRun.mockResolvedValue('7');
    debug.loadStatus
      .mockResolvedValueOnce({ active: true, runId: '7', results: [] })
      .mockResolvedValueOnce({ active: false, runId: '7', results: [diag('pass', 'wav, 32000 Hz, 1 channel(s), 16 bit')] });
    const result = await inspectSound('Sound\\fx\\a.wav');
    expect(debug.startRun).toHaveBeenCalledWith('audio.inspect', { asset: 'Sound\\fx\\a.wav' });
    expect(result.state).toBe('warn');
  });

  it('reports a missing file and a damaged file in plain words', async () => {
    debug.startRun.mockResolvedValue('8');
    debug.loadStatus.mockResolvedValue({ active: false, runId: '8', results: [diag('skip', null)] });
    expect((await inspectSound('gone.wav')).state).toBe('missing');
    debug.loadStatus.mockResolvedValue({ active: false, runId: '8', results: [diag('skip', null, 'No asset resolver is available.')] });
    expect(await inspectSound('gone.wav')).toEqual({ state: 'unreadable', warnings: ['No asset resolver is available.'] });
    debug.loadStatus.mockResolvedValue({ active: false, runId: '8', results: [diag('fail', null, 'The decoder rejected the file')] });
    const bad = await inspectSound('bad.wav');
    expect(bad.state).toBe('unreadable');
    expect(bad.warnings[0]).toMatch(/decoder rejected/);
  });
});

describe('sound layouts', () => {
  it.each(SOUND_TYPES)('%s places every schema field in a named section', async type => {
    const schema = (await loadSchema([type])).get(type)!;
    expect(placeFields(schema.bases, SOUND_LAYOUTS[type].sections).get(OTHER_SECTION)).toEqual([]);
    expect(Object.keys(SOUND_LAYOUTS[type].hints).filter(b => !schema.bases.includes(b))).toEqual([]);
  });

  it('link target table agrees with the schema', async () => {
    const schema = await loadSchema(SOUND_TYPES);
    for (const type of SOUND_TYPES) {
      for (const [base, targets] of schema.get(type)!.targets) {
        expect(LINK_TARGETS[type]?.[base], `${type}\\${base}`).toBe(targets.length <= 6 ? targets.join(',') : undefined);
      }
    }
  });
});
