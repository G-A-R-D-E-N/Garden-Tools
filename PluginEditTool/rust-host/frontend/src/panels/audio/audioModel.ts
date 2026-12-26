import type { AudioHost } from '../../core/backend';
import type { AudioForm } from './useAudioForm';

export type Mode = 'to-xwm' | 'from-xwm' | 'fuz-make' | 'fuz-extract' | 'lip-generate';

export const AUDIO_FILTER = 'Audio/video (*.wav;*.mp3;*.flac;*.ogg;*.m4a;*.wma;*.mp4;*.avi)|*.wav;*.mp3;*.flac;*.ogg;*.m4a;*.wma;*.mp4;*.avi|All files|*.*';
export const XWM_FILTER = 'xWMA (*.xwm)|*.xwm|All files|*.*';
export const FUZ_FILTER = 'Fuz voice file (*.fuz)|*.fuz|All files|*.*';
export const WAV_FILTER = 'Wave audio (*.wav)|*.wav|All files|*.*';
export const LIP_FILTER = 'Lip file (*.lip)|*.lip|All files|*.*';

export const BITRATES = [
  { value: 0, label: 'Auto (48000, xWMAEncode default)' },
  { value: 20000, label: '20000 bps -- 22050Hz mono / 32000Hz mono' },
  { value: 32000, label: '32000 bps -- 22050Hz stereo / 32000Hz stereo / 44100Hz mono+stereo' },
  { value: 48000, label: '48000 bps -- 32000Hz stereo / 44100Hz mono+stereo / 48000Hz stereo+5.1' },
  { value: 64000, label: '64000 bps -- 48000Hz stereo' },
  { value: 96000, label: '96000 bps -- 44100Hz stereo+5.1 / 48000Hz stereo' },
  { value: 160000, label: '160000 bps -- 48000Hz stereo' },
  { value: 192000, label: '192000 bps -- 44100Hz stereo+5.1 / 48000Hz stereo+5.1' },
];
export const OUT_FORMATS = ['wav', 'mp3', 'flac', 'ogg', 'm4a', 'wma'];

export const baseName = (p: string) => p.replace(/[\\/]+$/, '').split(/[\\/]/).pop() || p;

export type AudioJob = { source: string; execute: () => Promise<string> } | null;
type JobBuilder = (host: AudioHost, form: AudioForm) => AudioJob;

const toXwm: JobBuilder = (host, form) => {
  const source = form.xwmSource.value.trim();
  if (!source) return null;
  const output = form.xwmOutput.value.trim() || withExtension(source, 'xwm');
  const bitrate = Number(form.bitrate.value);
  return { source, execute: () => host.ConvertToXwm(source, output, bitrate > 0 ? bitrate : 48000, false) };
};

const fromXwm: JobBuilder = (host, form) => {
  const source = form.decSource.value.trim();
  if (!source) return null;
  const output = form.decOutput.value.trim() || withExtension(source, form.decFormat.value);
  return { source, execute: () => host.ConvertFromXwm(source, output, false) };
};

async function makeFuz(host: AudioHost, form: AudioForm, source: string): Promise<string> {
  const fuzOutputPath = form.fuzOutput.value.trim();
  const xwm = /\.xwm$/i.test(source) ? source : withExtension(source, 'xwm');
  if (xwm !== source) await host.ConvertToXwm(source, xwm, 48000, false);
  let lip = form.fuzLip.value.trim() || withExtension(source, 'lip');
  if (form.fuzNoLip.value) {
    lip = await host.StageDroppedFile('empty.lip', '');
    if (lip.startsWith('ERR:')) throw new Error(lip.slice(4));
  }
  return host.MakeFuz(lip, xwm, fuzOutputPath, false);
}

const fuzMake: JobBuilder = (host, form) => {
  const source = form.fuzAudioSource.value.trim();
  if (!source || !form.fuzOutput.value.trim()) return null;
  return { source, execute: () => makeFuz(host, form, source) };
};

async function extractFuz(host: AudioHost, form: AudioForm, source: string): Promise<string> {
  const outDir = dirOf(form.extXwmOut.value.trim()) || dirOf(form.extLipOut.value.trim()) || dirOf(source) || '.';
  const out = await host.ExtractFuz(source, outDir, false);
  if (form.extAlsoWav.value) {
    const stem = baseName(source).replace(/\.[^.]+$/, '');
    const wavOut = `${outDir.replace(/[\\/]+$/, '')}/${stem}.wav`;
    await host.ConvertFromXwm(`${outDir.replace(/[\\/]+$/, '')}/${stem}.xwm`, wavOut, false);
  }
  return out;
}

const fuzExtract: JobBuilder = (host, form) => {
  const source = form.extSource.value.trim();
  return source ? { source, execute: () => extractFuz(host, form, source) } : null;
};

const lipGenerate: JobBuilder = (host, form) => {
  const source = form.lipSource.value.trim();
  const text = form.lipText.value;
  if (!text.trim()) return null;
  if (source) {
    const output = form.lipOutput.value.trim() || withExtension(source, 'lip');
    return { source, execute: () => host.GenerateLip(source, text, output, false) };
  }
  const seconds = Number(form.lipSeconds.value);
  const output = form.lipOutput.value.trim();
  if (!(seconds > 0) || !output) return null;
  return { source: output, execute: () => host.GenerateLip('', text, output, false, seconds) };
};

export const JOBS: Record<Mode, JobBuilder> = {
  'to-xwm': toXwm,
  'from-xwm': fromXwm,
  'fuz-make': fuzMake,
  'fuz-extract': fuzExtract,
  'lip-generate': lipGenerate,
};

export function dirOf(path: string): string {
  const at = Math.max(path.lastIndexOf('/'), path.lastIndexOf('\\'));
  if (at < 0) return '';
  if (at === 0) return path[0];
  const dir = path.slice(0, at);
  return /^[A-Za-z]:$/.test(dir) ? `${dir}${path[at]}` : dir;
}

export function withExtension(path: string, extension: string): string {
  const slash = Math.max(path.lastIndexOf('/'), path.lastIndexOf('\\'));
  const dot = path.lastIndexOf('.');
  const base = dot > slash ? path.slice(0, dot) : path;
  return `${base}.${extension.replace(/^\./, '')}`;
}

export function normalizeAudioReply(out: string): string {
  const trimmed = out.trim();
  if (!trimmed.startsWith('{')) return out;
  let parsed: unknown;
  try { parsed = JSON.parse(trimmed); } catch { return out; }
  if (!parsed || typeof parsed !== 'object') return out;
  const reply = parsed as {
    ok?: boolean; error?: string; outputPath?: string; outputDir?: string;
    lipPath?: string; xwmPath?: string; bytes?: number; frameCount?: number;
  };
  if (reply.error) return `Error: ${reply.error}`;
  if (reply.ok === false) return 'Error: the audio operation failed.';
  const paths = [reply.outputPath, reply.lipPath, reply.xwmPath].filter((p): p is string => !!p);
  const dir = reply.outputDir || (paths[0] ? dirOf(paths[0]) : '');
  const details = [
    paths.length ? `output: ${paths.join(', ')}` : '',
    typeof reply.bytes === 'number' ? `bytes: ${reply.bytes}` : '',
    typeof reply.frameCount === 'number' ? `frames: ${reply.frameCount}` : '',
  ].filter(Boolean);
  return `RESULT: success\noutput -> ${dir || paths[0] || ''}${details.length ? `\n${details.join('\n')}` : ''}`;
}

export function modeVerb(m: Mode): string {
  return m === 'to-xwm' ? 'encoded' : m === 'from-xwm' ? 'decoded' : m === 'fuz-make' ? 'packed' : m === 'lip-generate' ? 'generated' : 'extracted';
}
export function modeLabel(m: Mode): string {
  return m === 'to-xwm' ? 'Convert to XWM' : m === 'from-xwm' ? 'Convert from XWM' : m === 'fuz-make' ? 'Make Fuz' : m === 'lip-generate' ? 'Generate LIP' : 'Extract Fuz';
}
const BATCH_RESULT = /^RESULT: (\d+)\/(\d+) converted/;
export function isSuccess(text: string, batch = BATCH_RESULT.exec(text)): boolean {
  return /^RESULT: success/.test(text) || (batch !== null && batch[1] === batch[2]);
}
export function makeBanner(text: string): { kind: 'ok' | 'error'; text: string } {
  const batch = BATCH_RESULT.exec(text);
  if (isSuccess(text, batch)) {
    const label = batch ? `Done -- ${batch[1]}/${batch[2]} converted` : 'Done';
    return { kind: 'ok', text: label };
  }
  return { kind: 'error', text: text.split('\n')[0] || 'Failed -- see output' };
}
