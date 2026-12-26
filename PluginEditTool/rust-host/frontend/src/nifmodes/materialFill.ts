import type { NifHost } from '../core/backend';
import type { useDialogs } from '../core/useDialogs';

interface EditsReport {
  shape: number; material: string; found: boolean; edits: { id: number; key: string; value: string }[]; textureSet?: string[]; source: string;
}
export type Reply<T> = T & { error?: string };

export const baseName = (path: string) => path.replace(/[\\/]+$/, '').split(/[\\/]/).pop() || path;
const sameEdits = (a: EditsReport['edits'], b: EditsReport['edits']) => JSON.stringify(a) === JSON.stringify(b);

interface FillContext {
  nif: NifHost;
  path: string;
  shape: number;
  confirm: ReturnType<typeof useDialogs>['confirm'];
  appendLog: (line: string) => void;
  setStatus: (status: string) => void;
  compare: () => Promise<unknown>;
}

export async function fillTextureSlots({ nif, path, shape, confirm, appendLog, setStatus, compare }: FillContext) {
  const plan = JSON.parse(await nif.MaterialTextureEdits(path, shape, '')) as Reply<EditsReport>;
  if (plan.error) throw new Error(plan.error);
  if (!plan.found) {
    setStatus(`Material file not found: ${plan.material}`);
    return;
  }
  if (plan.edits.length === 0) {
    setStatus('Texture slots already match the material.');
    return;
  }
  const cleared = plan.edits.filter(edit => edit.value === '').length;
  const clearing = cleared > 0 ? ` ${cleared} of them will be cleared: the material has no path for those slots.` : '';
  const creating = plan.textureSet ? ' The shape has no texture set, so one is created first.' : '';
  const approved = await confirm({
    title: 'Fill texture slots from the material?',
    message: `Write ${plan.edits.length} texture slot(s) from ${baseName(plan.material)} into ${baseName(path)}.${clearing}${creating} The file is overwritten in place.`,
    confirmLabel: 'Fill',
    danger: true,
  });
  if (!approved) return;
  const recheck = JSON.parse(await nif.MaterialTextureEdits(path, shape, '')) as Reply<EditsReport>;
  if (recheck.error) throw new Error(recheck.error);
  if (recheck.source !== plan.source || !sameEdits(recheck.edits, plan.edits)) {
    const changed = `Not saved: ${baseName(path)} or its material changed while the fill was waiting for confirmation. Run Fill again.`;
    appendLog(`✗ material fill on shape ${shape} -- ${changed}`);
    setStatus(changed);
    return;
  }
  if (plan.textureSet) {
    const created = await nif.CreateTextureSet(path, shape, plan.textureSet, '', plan.source);
    if (!/texture set OK/.test(created)) {
      appendLog(`✗ texture set on shape ${shape} -- ${created}`);
      setStatus(created);
      return;
    }
    appendLog(`✓ material fill on shape ${shape} -- ${plan.edits.length} slot(s)`);
    setStatus(`Filled ${plan.edits.length} texture slot(s).`);
    await compare();
    return;
  }
  const result = await nif.ApplyEdits(path, JSON.stringify(plan.edits), '', plan.source);
  const saved = /set OK/.test(result);
  appendLog(`${saved ? '✓' : '✗'} material fill on shape ${shape}${saved ? ` -- ${plan.edits.length} slot(s)` : ` -- ${result}`}`);
  if (!saved) {
    setStatus(result);
    return;
  }
  setStatus(`Filled ${plan.edits.length} texture slot(s).`);
  await compare();
}
