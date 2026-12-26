import type { NifHost } from '../core/backend';
import type { useDialogs } from '../core/useDialogs';
import { baseName, errorText, normal, parseMass, writeRefusal, type Shape } from './collisionModel';
import type { CollisionDonor } from './useCollisionDonor';
import type { CollisionSource } from './useCollisionSource';

export type WriteAction = 'set' | 'remove';

export interface WriteForm { fromDonor: boolean; shape: Shape; mass: string; outPath: string }

interface WriteContext {
  nif: NifHost;
  source: CollisionSource;
  form: WriteForm;
  donorState: CollisionDonor;
  askConfirm: ReturnType<typeof useDialogs>['confirm'];
  setOutput: (output: string) => void;
  setBusy: (busy: boolean) => void;
  appendLog: (line: string) => void;
}

const massFor = ({ fromDonor, shape, mass }: WriteForm) => fromDonor || shape !== 'hull' ? 0 : parseMass(mass);

function writeProblem(action: WriteAction, { source, form, donorState }: WriteContext): string {
  const { path, loadedPath, nodes, node } = source;
  const { donor, donorListed } = donorState;
  if (!loadedPath || normal(path) !== normal(loadedPath)) return 'Load collision for this NIF path before writing.';
  if (nodes.some(n => n.name === node && n.shared)) {
    return `Refused: more than one node is named '${node}'. Collision needs a node name that is unique in the NIF.`;
  }
  const refusal = writeRefusal(node, form.outPath.trim(), loadedPath, form.fromDonor ? donor : '');
  if (refusal) return refusal;
  if (massFor(form) === null) return 'Mass must be a number of kilograms a body can store, or blank for static.';
  if (action !== 'set' || !form.fromDonor) return '';
  if (!donor.trim()) return 'Pick a donor NIF to copy its collision from.';
  return normal(donor) !== normal(donorListed) ? 'Wait for the donor body list to finish loading, or fix the donor path.' : '';
}

export async function writeCollision(action: WriteAction, ctx: WriteContext) {
  const { nif, source, form, donorState, askConfirm, setOutput, setBusy, appendLog } = ctx;
  const problem = writeProblem(action, ctx);
  if (problem) { setOutput(problem); return; }
  const { loadedPath: sourcePath, loadedSource, node } = source;
  const { fromDonor, shape } = form;
  const { donor, donorBody, donorSource } = donorState;
  const target = form.outPath.trim();
  const massKg = massFor(form) ?? 0;
  setBusy(true);
  try {
    const run = async (overwrite: boolean) => {
      if (action === 'remove') return nif.CollisionRemove(sourcePath, node, target, overwrite, loadedSource);
      if (fromDonor) return nif.CollisionSet(sourcePath, node, target, 'donor_nif', donor, '', 0, donorBody, overwrite, loadedSource, donorSource);
      return nif.CollisionSet(sourcePath, node, target, 'kind', '', shape, massKg, undefined, overwrite, loadedSource, '');
    };
    let out = await run(false);
    if (out.startsWith('EXISTS:')) {
      const replace = await askConfirm({
        title: 'Replace existing file?',
        message: `${baseName(target)} already exists. Overwrite it with the collision output?`,
        confirmLabel: 'Overwrite',
        danger: true,
      });
      if (!replace) {
        setOutput(`Save cancelled -- ${baseName(target)} was left unchanged.`);
        return;
      }
      out = await run(true);
    }
    setOutput(out || '(no output)');
    appendLog(`${/RESULT: collision (set|removed) OK/.test(out) ? '✓' : '✗'} ${action === 'remove' ? 'remove' : 'set'} collision on ${node} → ${baseName(target)}`);
  } catch (e) {
    setOutput('Error: ' + errorText(e));
    appendLog(`✗ collision on ${node} -- ${errorText(e)}`);
  } finally { setBusy(false); }
}
