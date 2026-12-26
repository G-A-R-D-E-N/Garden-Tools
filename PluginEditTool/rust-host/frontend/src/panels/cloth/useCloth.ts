import { useEffect, useRef, useState } from 'react';
import { getNif } from '../../core/backend';
import { errorText } from '../nif/nifPanelText';
import {
  opsJson, parseReply, readCloth,
  type ClothFrames, type ClothOp, type ClothView, type GenerateOptions, type PreviewOptions,
} from './clothClient';

export function useCloth() {
  const nif = getNif();
  const [path, setPath] = useState('');
  const [block, setBlock] = useState(0);
  const [clothIndex, setClothIndex] = useState(0);
  const [view, setView] = useState<ClothView | null>(null);
  const [ops, setOps] = useState<ClothOp[]>([]);
  const [selected, setSelected] = useState<ReadonlySet<number>>(new Set());
  const [preview, setPreview] = useState<ClothFrames | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [notice, setNotice] = useState('');
  const opsRef = useRef<ClothOp[]>(ops);
  const viewRef = useRef<ClothView | null>(view);
  useEffect(() => { opsRef.current = ops; }, [ops]);
  useEffect(() => { viewRef.current = view; }, [view]);
  const simGenRef = useRef(0);
  const editChainRef = useRef<Promise<void>>(Promise.resolve());

  const run = async (work: () => Promise<void>) => {
    setBusy(true);
    setError('');
    setNotice('');
    try {
      await work();
    } catch (e) {
      setError(errorText(e));
    } finally {
      setBusy(false);
    }
  };

  const show = (next: ClothView, nextOps: ClothOp[]) => {
    simGenRef.current += 1;
    viewRef.current = next;
    opsRef.current = nextOps;
    setView(next);
    setOps(nextOps);
    setPreview(null);
  };

  const load = (from: string, atBlock: number) => run(async () => {
    if (!nif || !from) return;
    const next = await readCloth(nif, from, atBlock, []);
    simGenRef.current += 1;
    setPath(from);
    setBlock(atBlock);
    setClothIndex(0);
    setSelected(new Set());
    show(next, []);
  });

  const addOps = (added: ClothOp[]) => {
    const task = editChainRef.current.then(() => run(async () => {
      const currentView = viewRef.current;
      if (!nif || !currentView || !added.length) return;
      const nextOps = [...opsRef.current, ...added];
      const next = await readCloth(nif, path, block, nextOps);
      if (next.source !== currentView.source) throw new Error('The NIF changed on disk; open it again.');
      show(next, nextOps);
    }));
    editChainRef.current = task.catch(() => undefined);
    return task;
  };

  const undo = () => {
    const task = editChainRef.current.then(() => run(async () => {
      const currentView = viewRef.current;
      const currentOps = opsRef.current;
      if (!nif || !currentView || !currentOps.length) return;
      const undone = currentOps[currentOps.length - 1];
      const nextOps = currentOps.slice(0, -1);
      const next = await readCloth(nif, path, block, nextOps);
      if (next.source !== currentView.source) throw new Error('The NIF changed on disk; open it again.');
      const oldCount = currentView.cloths[clothIndex]?.particles.length;
      const newCount = next.cloths[clothIndex]?.particles.length;
      if (undone?.op === 'addParticle' || undone?.op === 'removeParticles' || oldCount !== newCount) {
        setSelected(new Set());
      }
      show(next, nextOps);
    }));
    editChainRef.current = task.catch(() => undefined);
    return task;
  };

  const reloadSaved = async (saved: string, targetBlock: number) => {
    simGenRef.current += 1;
    setPath(saved);
    setBlock(targetBlock);
    opsRef.current = [];
    setOps([]);
    setSelected(new Set());
    setPreview(null);
    setNotice(`Saved ${saved}`);
    if (!nif) return;
    try {
      const next = await readCloth(nif, saved, targetBlock, []);
      show(next, []);
    } catch (e) {
      viewRef.current = null;
      setView(null);
      setError(`Saved ${saved}, but reloading it failed: ${errorText(e)}`);
    }
  };

  const save = (outNif: string, overwrite: boolean) => run(async () => {
    if (!nif || !view || !ops.length) return;
    const reply = parseReply<{ saved: string }>(
      await nif.ClothApply(path, outNif, block, opsJson(ops), overwrite, view.source));
    await reloadSaved(reply.saved, block);
  });

  const generate = (donor: string, mesh: string, options: GenerateOptions, outNif: string, overwrite: boolean) =>
    run(async () => {
      if (!nif || !view) return;
      const reply = parseReply<{ saved: string }>(
        await nif.ClothGenerate(path, donor, mesh, JSON.stringify(options), outNif, overwrite, view.source));
      await reloadSaved(reply.saved, 0);
    });

  const attach = (outNif: string, overwrite: boolean) => run(async () => {
    if (!nif || !view) return;
    const donor = await nif.BrowseForFile('Select the NIF whose cloth to add', 'NIF mesh (*.nif)|*.nif|All files|*.*');
    if (!donor) return;
    const reply = parseReply<{ saved: string }>(await nif.ClothAttach(path, donor, outNif, overwrite, view.source));
    await reloadSaved(reply.saved, 0);
  });

  const simulate = (options: PreviewOptions) => run(async () => {
    if (!nif || !view) return;
    const gen = simGenRef.current;
    const frames = parseReply<ClothFrames>(await nif.ClothSimulate(path, block, opsJson(ops), JSON.stringify(options)));
    if (simGenRef.current !== gen) return;
    setPreview(frames);
  });

  const chooseCloth = (index: number) => {
    simGenRef.current += 1;
    setClothIndex(index);
    setSelected(new Set());
    setPreview(null);
  };

  return {
    nif, path, block, clothIndex, view, ops, selected, preview, busy, error, notice,
    cloth: view?.cloths[clothIndex] ?? null,
    setSelected, setError, chooseCloth, stopPreview: () => setPreview(null),
    load, addOps, undo, save, attach, generate, simulate,
  };
}

export type ClothState = ReturnType<typeof useCloth>;
