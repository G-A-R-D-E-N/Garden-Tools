import { loadStatus, startRun } from '../../panels/debug/debugTools';

export const USUAL_SAMPLE_RATES = [44100, 48000];
export const EXPECTED_BITS = 16;

export interface SoundInfo { container: string; sampleRate: number; channels: number; bits: number }

export type SoundCheck =
  | { state: 'ok'; info: SoundInfo; warnings: [] }
  | { state: 'warn'; info: SoundInfo; warnings: string[] }
  | { state: 'missing'; warnings: string[] }
  | { state: 'unreadable'; warnings: string[] };

const SUMMARY = /^(\w+), (\d+) Hz, (\d+) channel\(s\), (\d+) bit/;

export function parseSoundSummary(text: string): SoundInfo | null {
  const m = SUMMARY.exec(text.trim());
  return m ? { container: m[1], sampleRate: Number(m[2]), channels: Number(m[3]), bits: Number(m[4]) } : null;
}

export function nameWarnings(name: string): string[] {
  return /\.(wav|xwm)$/i.test(name.trim()) ? [] : [`${name} is not a .wav or .xwm file. Fallout 4 reads sound files in those two formats.`];
}

export function formatWarnings(info: SoundInfo): string[] {
  const out: string[] = [];
  if (!USUAL_SAMPLE_RATES.includes(info.sampleRate)) {
    out.push(`This file is ${info.sampleRate} Hz. Most Fallout 4 sound is 44100 or 48000 Hz. Other rates are used by a few game files, so it may still work.`);
  }
  if (info.container === 'wav' && info.bits !== EXPECTED_BITS) {
    out.push(`This file is ${info.bits}-bit. The usual format for Fallout 4 sound is ${EXPECTED_BITS}-bit.`);
  }
  return out;
}

export function judge(name: string, info: SoundInfo): SoundCheck {
  const warnings = [...nameWarnings(name), ...formatWarnings(info)];
  return warnings.length === 0 ? { state: 'ok', info, warnings: [] } : { state: 'warn', info, warnings };
}

const pause = (ms: number) => new Promise(resolve => setTimeout(resolve, ms));

export type SoundInspector = (name: string) => Promise<SoundCheck>;

export const inspectSound: SoundInspector = async name => {
  const runId = await startRun('audio.inspect', { asset: name });
  let status = await loadStatus();
  for (let tries = 0; (status.active || status.runId !== runId) && tries < 60; tries += 1) {
    await pause(100);
    status = await loadStatus();
  }
  const result = status.runId === runId ? status.results[0] : undefined;
  if (!result) return { state: 'unreadable', warnings: ['The check did not finish. Try again.'] };
  if (result.status === 'skip') {
    return result.detail?.startsWith('No asset resolver')
      ? { state: 'unreadable', warnings: [result.detail] }
      : { state: 'missing', warnings: [`${name} was not found in the game files or the loose files.`] };
  }
  const info = result.left ? parseSoundSummary(result.left.value) : null;
  if (!info || result.status === 'fail' || result.status === 'error') {
    return { state: 'unreadable', warnings: [result.detail || 'The file could not be read as sound.'] };
  }
  return judge(name, info);
};
