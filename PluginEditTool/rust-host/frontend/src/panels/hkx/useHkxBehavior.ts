import { useEffect, useMemo, useRef, useState } from 'react';
import { getHkx } from '../../core/backend';
import {
  applyAllLocally,
  editBehavior,
  readBehaviorAuthoring,
  validateBehavior,
  type HkxAuthoringModel,
  type HkxBehaviorEdit,
  type HkxGraphValidation,
} from './behavior/behaviorAuthoringClient';
import { meshPathOf, previewClipPath } from './behavior/bgsGraphLayout';
import { messageOf } from './hkxPanelParsing';
import { readProjectChain } from './skeleton/hkxChainClient';

// null while the lookup runs; '' when no project could be read.
export function useBgsAnimationRoot(behaviorPath: string, dataFolder: string, mo2Folder: string): string | null {
  const [found, setFound] = useState({ key: '', root: '' });
  const meshPath = meshPathOf(behaviorPath);
  const known = meshPath && (dataFolder || mo2Folder) && getHkx()?.ProjectChain;
  const key = known ? [meshPath, dataFolder, mo2Folder].join('|') : '';

  useEffect(() => {
    const host = getHkx();
    if (!key || !host) return;
    let alive = true;
    readProjectChain(host, meshPath, { dataFolder, mo2Folder, profile: '' })
      .then(chain => chain.animation_root ?? '', () => '')
      .then(root => { if (alive) setFound({ key, root }); });
    return () => { alive = false; };
  }, [key, meshPath, dataFolder, mo2Folder]);

  if (!key) return '';
  return found.key === key ? found.root : null;
}

export function useHkxBehavior(sources: { globalDataFolder: string; globalMo2Instance: string }) {
  const [behaviorPath, setBehaviorPath] = useState('');
  const [behaviorBaseModel, setBehaviorBaseModel] = useState<HkxAuthoringModel | null>(null);
  const [behaviorEdits, setBehaviorEdits] = useState<HkxBehaviorEdit[]>([]);
  const [behaviorValidation, setBehaviorValidation] = useState<HkxGraphValidation | null>(null);
  const [behaviorBusy, setBehaviorBusy] = useState(false);
  const behaviorBusyRef = useRef(false);
  const loadedBehaviorPathRef = useRef('');
  const [loadedBehaviorPath, setLoadedBehaviorPath] = useState('');
  const animationRoot = useBgsAnimationRoot(loadedBehaviorPath, sources.globalDataFolder, sources.globalMo2Instance);
  const [behaviorNotice, setBehaviorNotice] = useState('');
  const [behaviorError, setBehaviorError] = useState('');
  const [activeBehaviorClip, setActiveBehaviorClip] = useState<number | null>(null);

  const readAndValidateBehavior = async (host: NonNullable<ReturnType<typeof getHkx>>, path: string) => {
    const model = await readBehaviorAuthoring(host, path);
    if (!host.ValidateBehaviorGraph) return { model, validation: model.validation, warning: ' (deep validation is not available in this host build)' };
    try {
      return { model, validation: await validateBehavior(host, path), warning: '' };
    } catch (e) {
      return { model, validation: model.validation, warning: ` (deep validation failed: ${messageOf(e)})` };
    }
  };

  const setLoaded = (path: string) => {
    loadedBehaviorPathRef.current = path;
    setLoadedBehaviorPath(path);
  };

  const openBehaviorFile = async (overridePath?: string) => {
    const host = getHkx();
    const target = (overridePath ?? behaviorPath).trim();
    if (!host || !target) return;
    if (behaviorBusyRef.current) {
      setBehaviorError('A save or reload is running, so that file was not opened. Open it again when it finishes.');
      return;
    }
    if (behaviorEdits.length > 0) {
      setBehaviorError(`${behaviorEdits.length} queued edit(s) would be lost, so that file was not opened. Save or Discard them first.`);
      return;
    }
    behaviorBusyRef.current = true;
    setBehaviorBusy(true);
    setBehaviorError('');
    setBehaviorNotice('');
    try {
      const { model, validation, warning } = await readAndValidateBehavior(host, target);
      setLoaded(target);
      setBehaviorPath(target);
      setBehaviorBaseModel(model);
      setActiveBehaviorClip(null);
      setBehaviorValidation(validation);
      setBehaviorNotice(`Loaded ${model.nodes.length} nodes, ${model.clips.length} clips, ${model.variables.length} variables, ${model.events.length} events.${warning}`);
    } catch (e) {
      setLoaded('');
      setBehaviorBaseModel(null);
      setBehaviorValidation(null);
      setBehaviorError(messageOf(e));
    } finally {
      behaviorBusyRef.current = false;
      setBehaviorBusy(false);
    }
  };

  const queueBehaviorEdit = (edit: HkxBehaviorEdit) => {
    if (behaviorBusyRef.current) {
      setBehaviorError('A save or reload is running, so that edit was not queued. Repeat it when it finishes.');
      return;
    }
    setBehaviorEdits(prev => [...prev, edit]);
  };

  const saveBehaviorEdits = async (outPath: string, overwrite: boolean) => {
    const host = getHkx();
    const src = loadedBehaviorPathRef.current;
    const editsToSave = [...behaviorEdits];
    if (!host || !src || editsToSave.length === 0 || behaviorBusyRef.current) return;
    behaviorBusyRef.current = true;
    setBehaviorBusy(true);
    setBehaviorError('');
    try {
      const reply = await editBehavior(host, src, editsToSave, outPath, overwrite);
      const savedPath = reply.path || outPath;
      const { model, validation, warning } = await readAndValidateBehavior(host, savedPath);
      setLoaded(savedPath);
      setBehaviorPath(savedPath);
      setBehaviorBaseModel(model);
      setBehaviorEdits(prev => prev.slice(editsToSave.length));
      setBehaviorValidation(validation);
      setBehaviorNotice(`Saved ${reply.applied} edit(s) to ${savedPath} (${reply.size} bytes).${warning}`);
    } catch (e) {
      setBehaviorError(messageOf(e));
    } finally {
      behaviorBusyRef.current = false;
      setBehaviorBusy(false);
    }
  };

  const effectiveBehaviorModel = useMemo(
    () => (behaviorBaseModel ? applyAllLocally(behaviorBaseModel, behaviorEdits) : null),
    [behaviorBaseModel, behaviorEdits],
  );

  const resolveClipAnimation = (animation: string) =>
    previewClipPath(loadedBehaviorPathRef.current, animation, animationRoot);

  return {
    behaviorPath, setBehaviorPath, behaviorBaseModel, setBehaviorEdits, behaviorEdits,
    behaviorValidation, behaviorBusy, behaviorNotice, behaviorError,
    activeBehaviorClip, setActiveBehaviorClip, effectiveBehaviorModel,
    openBehaviorFile, queueBehaviorEdit, saveBehaviorEdits, resolveClipAnimation, loadedBehaviorPath, animationRoot,
  };
}
