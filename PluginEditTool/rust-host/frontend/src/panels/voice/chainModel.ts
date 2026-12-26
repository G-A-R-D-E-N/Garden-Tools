import type { ChainStep, EffectSpec, Vst3Plugin } from '../../core/hosts/voice';

export const EMPTY_CHAIN = '{"effects":[]}';

let nextStepId = 0;
const freshId = () => `s${++nextStepId}`;

export function toSteps(effects: unknown): ChainStep[] {
  if (!Array.isArray(effects)) return [];
  return effects
    .filter((e): e is Partial<ChainStep> => !!e && typeof e === 'object' && typeof (e as ChainStep).type === 'string')
    .map(e => ({
      id: freshId(),
      type: e.type as string,
      enabled: e.enabled !== false,
      params: { ...e.params },
      ...(e.type === 'vst3' ? { plugin: e.plugin, classId: e.classId, name: e.name } : {}),
    }));
}

export function readChain(json: string): ChainStep[] {
  try {
    return toSteps((JSON.parse(json) as { effects?: unknown }).effects);
  } catch {
    return [];
  }
}

export const chainJson = (steps: ChainStep[]) => JSON.stringify({
  effects: steps.map(step => {
    const copy = { ...step };
    delete copy.id;
    return copy;
  }),
});

export function newStep(spec: EffectSpec): ChainStep {
  return { id: freshId(), type: spec.type, enabled: true, params: Object.fromEntries(spec.params.map(p => [p.key, p.default])) };
}

export const vst3Step = (info: Vst3Plugin): ChainStep =>
  ({ id: freshId(), type: 'vst3', enabled: true, params: {}, plugin: info.plugin, classId: info.classId, name: info.name });

export function moveStep(steps: ChainStep[], index: number, by: -1 | 1): ChainStep[] {
  const to = index + by;
  if (to < 0 || to >= steps.length) return steps;
  const next = [...steps];
  [next[index], next[to]] = [next[to], next[index]];
  return next;
}

export interface BulkJob { source: string; relative: string; output: string }

function fold(path: string): string {
  const parts: string[] = [];
  for (const part of path.replace(/\\/g, '/').toLowerCase().split('/')) {
    if (part === '..') parts.pop();
    else if (part !== '.' && (part !== '' || parts.length < 2)) parts.push(part);
  }
  return parts.join('/');
}

export function planBulk(
  files: { path: string; relative: string; canonicalPath?: string }[],
  outDir: string,
  resolvedOutDir?: string,
): { jobs: BulkJob[]; skipped: string[] } {
  const root = outDir.replace(/[\\/]+$/, '');
  const resolvedRoot = (resolvedOutDir || outDir).replace(/[\\/]+$/, '');
  const sources = new Set(files.map(f => fold(f.canonicalPath || f.path)));
  const taken = new Set<string>();
  const jobs: BulkJob[] = [];
  const skipped: string[] = [];
  for (const file of files) {
    const stem = file.relative.replace(/\.[^./]+$/, '');
    const output = `${root}/${stem}.wav`;
    const key = fold(`${resolvedRoot}/${stem}.wav`);
    if (sources.has(key)) skipped.push(`${file.relative}: the output would overwrite a source file`);
    else if (taken.has(key)) skipped.push(`${file.relative}: another file already produces the same output name`);
    else jobs.push({ source: file.path, relative: file.relative, output });
    taken.add(key);
  }
  return { jobs, skipped };
}
