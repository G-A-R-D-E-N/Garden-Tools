import { useMemo, useState, type RefObject } from 'react';
import type { HkxHost } from '../../../core/backend';
import {
  applyAllLocally, describeValidation, editBehavior, readBehaviorAuthoring, validateBehavior,
  type HkxAuthoringModel, type HkxBehaviorEdit, type HkxGraphValidation,
} from './behaviorAuthoringClient';
import type { BehaviorDrafts, PatchDrafts, Pending } from './behaviorEditorModel';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

export type Positions = Record<string, { x: number; y: number }>;

export function useBehaviorDrafts() {
  const [drafts, setDrafts] = useState<BehaviorDrafts>({
    pendingEvent: 0, outPath: '', overwrite: false, newEvent: '', newState: { name: '', id: '', node: '' }, newVariable: '',
    newVariableType: 0, renameAt: 0, renameTo: '', newBindingPath: '', newBindingVariable: 0,
  });
  const patch: PatchDrafts = change => setDrafts(d => ({ ...d, ...change }));
  return { drafts, patch };
}

export function useBehaviorSession(host: HkxHost | undefined, path: string, positionsRef: RefObject<Positions>) {
  const [source, setSource] = useState('');
  const [base, setBase] = useState<HkxAuthoringModel | null>(null);
  const [edits, setEdits] = useState<HkxBehaviorEdit[]>([]);
  const [machine, setMachine] = useState(0);
  const [pending, setPending] = useState<Pending | null>(null);
  const [check, setCheck] = useState<HkxGraphValidation | null>(null);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const model = useMemo(() => (base ? applyAllLocally(base, edits) : null), [base, edits]);

  const [seenPath, setSeenPath] = useState(path);
  if (seenPath !== path) {
    setSeenPath(path);
    setSource('');
    setBase(null);
    setEdits([]);
    setPending(null);
    setCheck(null);
    setNotice('');
    setError('');
  }

  const guard = async (work: () => Promise<void>) => {
    setBusy(true);
    setError('');
    try {
      await work();
    } catch (e) {
      setError(messageOf(e));
      setNotice('');
    } finally {
      setBusy(false);
    }
  };

  const adopt = (file: string, found: HkxAuthoringModel) => {
    positionsRef.current = {};
    setSource(file);
    setBase(found);
    setEdits([]);
    setCheck(found.validation);
  };

  const open = (file: string, keepNotice = '') => guard(async () => {
    if (!host) throw new Error('no host');
    const found = await readBehaviorAuthoring(host, file);
    adopt(file, found);
    setMachine(0);
    setPending(null);
    setNotice(keepNotice || `${found.graph_name || 'behavior'}: ${found.states.length} states, ${found.transitions.length} transitions, ${describeValidation(found.validation)}`);
  });

  const queue = (edit: HkxBehaviorEdit) => {
    if (edits.some(e => e.kind === 'remove_subtree')) {
      setError('a queued subtree removal renumbers nodes: save or discard the edits and reopen before queuing more');
      return;
    }
    setError('');
    setEdits(list => [...list, edit]);
    setNotice('');
  };

  const preview = () => guard(async () => {
    if (!host) throw new Error('no host');
    const reply = await editBehavior(host, source, edits, '', false);
    setCheck(reply.after);
    setNotice(`preview: ${reply.applied} edits accepted, result has ${describeValidation(reply.after)}; nothing is written`);
  });

  const save = (outPath: string, overwrite: boolean) => guard(async () => {
    if (!host) throw new Error('no host');
    const target = outPath.trim();
    if (!target) throw new Error('choose an output path before saving');
    const reply = await editBehavior(host, source, edits, target, overwrite);
    if (!reply.written) throw new Error('the host did not write the file; the edits are kept');
    const found = await readBehaviorAuthoring(host, target);
    adopt(target, found);
    setNotice(`saved ${reply.applied} edits to ${target} and reopened it: ${describeValidation(found.validation)}`);
  });

  const validate = () => guard(async () => {
    if (!host) throw new Error('no host');
    const found = await validateBehavior(host, source);
    setCheck(found);
    setNotice(`file: ${describeValidation(found)}`);
  });

  const discard = () => setEdits([]);

  return {
    base, model, edits, machine, setMachine, pending, setPending, check, notice, error, setError, busy,
    open, queue, preview, save, validate, discard,
  };
}
