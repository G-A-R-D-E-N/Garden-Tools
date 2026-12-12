import { useState, useEffect, useCallback, useMemo, useRef } from 'react';
import { Clock, X, Play, ChevronLeft, ChevronRight, XCircle, FolderOpen, ExternalLink, PanelTopClose } from 'lucide-react';
import { getHkx, getNif, type HkxAnimationInspect, type HkxBone, type HkxClipInfo, type HkxPoseBoth } from '../../core/backend';
import { autoFillFromHkxFile } from './hkxAutoFill';
import DataFilePicker from '../../dataFiles/DataFilePicker';
import { useHkxPopoutHost } from '../../popout/useHkxPopoutHost';
import type { HkxBodySpec } from '../../popout/hkxPopoutProtocol';

type RigBone = HkxBone & { lock?: boolean };
type RigSlot = { name: string; named: boolean };
type RigFrame = { bone: number; has_frame: boolean };
type RigPartition = { name: string; named: boolean; start_bone: number; num_bones: number };
type Rig = {
  name: string;
  bones: RigBone[];
  reference_floats?: number[];
  float_slots?: RigSlot[];
  local_frames?: RigFrame[];
  partitions?: RigPartition[];
};
import { EditorTabPanel, EditorTabs } from '../../Editors/EditorTabs';
import HkxViewport, { type HkxBody } from './HkxViewport';
import { loadSkinnedBody } from './hkxBody';
import HkxSubgraphTools from './behavior/HkxSubgraphTools';
import HkxAnimationIndexTools from './animation/HkxAnimationIndexTools';
import HkxChainTools from './skeleton/HkxChainTools';
import HkxSweepTools from './animation/HkxSweepTools';
import HkxCharacterTools from './skeleton/HkxCharacterTools';
import HkxRagdollTools from './skeleton/HkxRagdollTools';
import type { RagdollScene } from './skeleton/hkxRagdollScene';
import HkxBgsTools from './io/HkxBgsTools';
import HkxTimelineTools from './animation/HkxTimelineTools';
import HkxTrackTable from './animation/HkxTrackTable';
import HkxConvertTools from './io/HkxConvertTools';
import HkxSceneTools from './io/HkxSceneTools';
import HkxInspectTools from './io/HkxInspectTools';
import HkxGltfSavePanel from './io/HkxGltfSavePanel';
import BgsGraphStudio from './behavior/BgsGraphStudio';
import BgsSymbolBrowser from './behavior/BgsSymbolBrowser';
import BgsClipBrowser from './behavior/BgsClipBrowser';
import {
  applyAllLocally,
  editBehavior,
  readBehaviorAuthoring,
  validateBehavior,
  type HkxAuthoringModel,
  type HkxBehaviorEdit,
  type HkxGraphValidation,
} from './behavior/behaviorAuthoringClient';
import { resolveClipAnimationPath } from './behavior/bgsGraphLayout';
import { advanceTime, normalizeSpeed, PLAYBACK_SPEEDS, playbackRate } from '../../util/playbackSpeed';
import { referenceModelPose } from '../../util/hkxViewOptions';
import { parseMotionAt, parseMotionShape, type MotionPose, type MotionShape, type MotionState } from '../../util/rootMotionView';
import { useIsPaneActive } from '../../Shell/workbenchContext';
import '../papyrus/PapyrusPanel.css';
import '../nif/NifPanel.css';
import '../cell/viewport/CellViewportStage.css';
import './HkxPanel.css';

interface ClipInfo { duration: number; frameCount: number; }
interface ClipHandle { skeleton: string; animation: string; }
type HkxSectionTab = 'playback' | 'graph' | 'symbols' | 'character' | 'subgraph' | 'inspect' | 'convert';

const HKX_TABS = [
  { id: 'playback', label: 'Playback' },
  { id: 'graph', label: 'Behavior Graph' },
  { id: 'symbols', label: 'Symbols' },
  { id: 'character', label: 'Character & Ragdoll' },
  { id: 'subgraph', label: 'Subgraph & Chain' },
  { id: 'inspect', label: 'Inspect & Tracks' },
  { id: 'convert', label: 'Convert & Export' },
];

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));
const fmt = (values: number[]) => values.map(v => v.toFixed(3)).join(', ');

function parseHost<T extends { bones: HkxBone[] }>(raw: string | object): T {
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as T & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  if (!parsed.bones) throw new Error('no bones');
  return parsed;
}

const isFiniteNumber = (value: unknown): value is number => typeof value === 'number' && Number.isFinite(value);
const isFiniteVector = (value: unknown, length: number) =>
  Array.isArray(value) && value.length === length && value.every(isFiniteNumber);

function checkBones(bones: Array<Partial<HkxBone> | null>): void {
  for (const bone of bones) {
    if (!bone || !isFiniteVector(bone.translation, 3) || !isFiniteVector(bone.rotation, 4) || !isFiniteVector(bone.scale, 3)) {
      throw new Error(`no finite transform for bone "${bone?.name ?? ''}"`);
    }
  }
}

function parseBoth(raw: string | object): HkxPoseBoth {
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as Partial<HkxPoseBoth> & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  if (!isFiniteNumber(parsed.duration)) throw new Error('clip duration is missing or not finite');
  if (!parsed.local || !parsed.model) throw new Error('no bones');
  checkBones(parsed.local);
  checkBones(parsed.model);
  return parsed as HkxPoseBoth;
}

function parseClip(raw: string | object): HkxClipInfo {
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as Partial<HkxClipInfo> & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  if (!parsed.skeleton_match) throw new Error('no clip info');
  return parsed as HkxClipInfo;
}

function parseInspect(raw: string | object): HkxAnimationInspect {
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as Partial<HkxAnimationInspect> & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  if (typeof parsed.kind !== 'string' || !parsed.kind) throw new Error('inspected clip has no kind');
  if (!isFiniteNumber(parsed.track_count) || !isFiniteNumber(parsed.annotation_count)) {
    throw new Error('inspected clip has no track or annotation count');
  }
  if (!Array.isArray(parsed.annotations)) throw new Error('inspected clip has no annotation tracks');
  return parsed as HkxAnimationInspect;
}

function annotationSummary(inspect: HkxAnimationInspect): string {
  return inspect.annotations
    .map(track => `${track.name || 'Annotations'}: ${track.entries.map(entry => `${entry.time.toFixed(3)}s ${entry.text}`).join(', ')}`)
    .join(' · ');
}

function matchNote(info: HkxClipInfo): string {
  if (info.skeleton_match === 'match') {
    return `Clip was authored for skeleton "${info.original_skeleton_name}", which matches the selected skeleton.`;
  }
  if (info.skeleton_match === 'mismatch') {
    return `Clip was authored for skeleton "${info.original_skeleton_name}", not "${info.skeleton_name}". `
      + 'The preview applies the clip to the bone indices of the selected skeleton, so the bones shown may not correspond.';
  }
  return 'Skeleton compatibility unverified: the clip or skeleton name is empty, or the clip holds more than one binding.';
}

export interface HkxClipOpenRequest {
  skeleton: string;
  animation: string;
  n: number;
}

export default function HkxPanel({ onClose, clipRequest = null, onClipRequestHandled }: {
  onClose: () => void; clipRequest?: HkxClipOpenRequest | null; onClipRequestHandled?: () => void;
}) {
  const [section, setSection] = useState<HkxSectionTab>('playback');
  const [globalDataFolder, setGlobalDataFolder] = useState('');
  const [globalMo2Instance, setGlobalMo2Instance] = useState('');
  const [skeletonPath, setSkeletonPath] = useState(() => localStorage.getItem('hkx.skeletonPath') ?? '');
  const [animationPath, setAnimationPath] = useState(() => localStorage.getItem('hkx.animationPath') ?? '');
  const [skeletonInfo, setSkeletonInfo] = useState('');
  const [rig, setRig] = useState<Rig | null>(null);
  const [clipInfo, setClipInfo] = useState<HkxClipInfo | null>(null);
  const [inspect, setInspect] = useState<HkxAnimationInspect | null>(null);
  const [inspectError, setInspectError] = useState('');
  const [loaded, setLoaded] = useState<ClipHandle | null>(null);
  const [clip, setClip] = useState<ClipInfo | null>(null);
  const [time, setTime] = useState(0);
  const [playing, setPlaying] = useState(false);
  const [speed, setSpeed] = useState(1);
  const [modelBones, setModelBones] = useState<HkxBone[] | null>(null);
  const [ragdollScene, setRagdollScene] = useState<RagdollScene | null>(null);
  const [localBones, setLocalBones] = useState<HkxBone[] | null>(null);
  const [selected, setSelected] = useState(0);
  const [busy, setBusy] = useState(false);
  const [motionShape, setMotionShape] = useState<MotionShape | null>(null);
  const [motionAt, setMotionAt] = useState<{ pose: MotionPose; frame: number; frameCount: number } | null>(null);
  const [body, setBody] = useState<HkxBody | null>(null);
  const [bodySpec, setBodySpec] = useState<HkxBodySpec | null>(null);
  const [textureMisses, setTextureMisses] = useState<string[]>([]);
  const [autoFillNote, setAutoFillNote] = useState('');
  const [autoRagdollPath, setAutoRagdollPath] = useState('');
  const [autoMapperPath, setAutoMapperPath] = useState('');
  const [autoProjectPath, setAutoProjectPath] = useState('');
  const [autoSkeletonNifPath, setAutoSkeletonNifPath] = useState('');
  const [autoBodyNifPath, setAutoBodyNifPath] = useState('');
  const [behaviorPath, setBehaviorPath] = useState('');
  const [behaviorBaseModel, setBehaviorBaseModel] = useState<HkxAuthoringModel | null>(null);
  const [behaviorEdits, setBehaviorEdits] = useState<HkxBehaviorEdit[]>([]);
  const [behaviorValidation, setBehaviorValidation] = useState<HkxGraphValidation | null>(null);
  const [behaviorBusy, setBehaviorBusy] = useState(false);
  const behaviorBusyRef = useRef(false);
  const loadedBehaviorPathRef = useRef('');
  const [behaviorNotice, setBehaviorNotice] = useState('');
  const [behaviorError, setBehaviorError] = useState('');
  const [activeBehaviorClip, setActiveBehaviorClip] = useState<number | null>(null);
  const [error, setError] = useState('');

  const clipRef = useRef<ClipHandle | null>(null);
  const wantedRef = useRef(0);
  const timeRef = useRef(0);
  const poseBusyRef = useRef(false);
  const motionShapeRef = useRef<MotionShape | null>(null);

  const unavailable = !getHkx();
  const duration = clip?.duration ?? 0;
  const frameStep = clip && clip.frameCount > 1 ? clip.duration / (clip.frameCount - 1) : 0;
  const rate = playbackRate(frameStep, speed);
  const frameIndex = frameStep > 0 ? Math.round(time / frameStep) : 0;
  const reference = useMemo(() => (rig ? referenceModelPose(rig.bones) : null), [rig]);
  const motion = useMemo<MotionState | null>(
    () => (motionShape && motionAt
      ? { shape: motionShape, at: motionAt.pose, frame: motionAt.frame, frameCount: motionAt.frameCount, playing } : null),
    [motionShape, motionAt, playing]);
  const stale = loaded !== null && (skeletonPath.trim() !== loaded.skeleton || animationPath.trim() !== loaded.animation);

  useEffect(() => { localStorage.setItem('hkx.skeletonPath', skeletonPath); }, [skeletonPath]);
  useEffect(() => { localStorage.setItem('hkx.animationPath', animationPath); }, [animationPath]);
  useEffect(() => {
    let alive = true;
    (async () => {
      const settingsHost = window.chrome?.webview?.hostObjects?.settings;
      if (!settingsHost?.GetSettings) return;
      try {
        const raw = await settingsHost.GetSettings();
        const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as {
          DataFolder?: string;
          Mo2InstancePath?: string;
        };
        if (!alive) return;
        if (typeof parsed.DataFolder === 'string') setGlobalDataFolder(parsed.DataFolder.trim());
        if (typeof parsed.Mo2InstancePath === 'string') setGlobalMo2Instance(parsed.Mo2InstancePath.trim());
      } catch (err) {
        console.warn('Failed to load FO4IDE settings:', err);
      }
    })();
    return () => { alive = false; };
  }, []);
  const changeSkeletonPath = (path: string) => { setPlaying(false); setSkeletonPath(path); };
  const changeAnimationPath = (path: string) => { setPlaying(false); setAnimationPath(path); };
  const showBody = async (nifPath: string, textureRoot: string) => {
    const nif = getNif();
    if (!nif) { setError('NIF bridge unavailable.'); return; }
    try {
      setTextureMisses([]);
      setBody(await loadSkinnedBody(nif, nifPath, textureRoot, rel => setTextureMisses(found => (found.includes(rel) ? found : [...found, rel]))));
      setBodySpec({ nifPath, textureRoot });
      setError('');
    } catch (e) {
      setError(messageOf(e));
    }
  };

  const pump = useCallback(async () => {
    const host = getHkx();
    if (!host || poseBusyRef.current) return;
    poseBusyRef.current = true;
    try {
      for (;;) {
        const handle = clipRef.current;
        if (!handle) return;
        const at = wantedRef.current;
        try {
          const wantsMotion = motionShapeRef.current !== null && host.ExtractedMotion !== undefined;
          const [raw, motionPose] = await Promise.all([
            host.PoseBoth(handle.skeleton, handle.animation, at),
            wantsMotion ? host.ExtractedMotion!(handle.animation, at, false, false).then(parseMotionAt).catch(() => undefined) : Promise.resolve(null),
          ]);
          const both = parseBoth(raw);
          if (clipRef.current !== handle) continue;
          if (wantsMotion && motionPose !== undefined) {
            const step = both.frame_count > 1 ? both.duration / (both.frame_count - 1) : 0;
            setMotionAt(motionPose ? { pose: motionPose, frame: step > 0 ? Math.round(at / step) : 0, frameCount: both.frame_count } : null);
          }
          setModelBones(both.model);
          setLocalBones(both.local);
          setClip({ duration: both.duration, frameCount: both.frame_count });
          setError('');
          if (wantedRef.current === at) return;
        } catch (e) {
          if (clipRef.current !== handle || wantedRef.current !== at) continue;
          setError(messageOf(e));
          setPlaying(false);
          return;
        }
      }
    } finally {
      poseBusyRef.current = false;
    }
  }, []);

  const moveTo = useCallback((next: number) => {
    timeRef.current = next;
    wantedRef.current = next;
    setTime(next);
    void pump();
  }, [pump]);

  const paneActive = useIsPaneActive();

  useEffect(() => {
    if (!paneActive || !playing || duration <= 0) return;
    let last: number | undefined;
    let raf = 0;
    const tick = (now: number) => {
      const dt = last === undefined ? 0 : Math.max(0, now - last) / 1000;
      last = now;
      moveTo(advanceTime(timeRef.current, dt * rate, duration));
      raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(raf);
  }, [paneActive, playing, duration, rate, moveTo]);

  const load = async (overrideSkeleton?: string, overrideAnimation?: string) => {
    const host = getHkx();
    const sk = (overrideSkeleton ?? skeletonPath).trim();
    const an = (overrideAnimation ?? animationPath).trim();
    if (!host || !sk || !an) return;
    clipRef.current = null;
    setPlaying(false);
    setBusy(true);
    setError('');
    setClip(null);
    setModelBones(null);
    setLocalBones(null);
    setSkeletonInfo('');
    setRig(null);
    setClipInfo(null);
    setInspect(null);
    setInspectError('');
    motionShapeRef.current = null;
    setMotionShape(null);
    setMotionAt(null);
    setLoaded(null);
    setSelected(0);
    try {
      const skeleton = parseHost<Rig>(await host.Skeleton(sk));
      const info = parseClip(await host.LoadClip(sk, an));
      clipRef.current = { skeleton: sk, animation: an };
      const count = (n: number, one: string, many: string) => `${n} ${n === 1 ? one : many}`;
      const extras: string[] = [];
      const partitions = skeleton.partitions?.length ?? 0;
      const slots = skeleton.float_slots?.length ?? 0;
      const locked = skeleton.bones.filter(b => b.lock).length;
      if (partitions > 0) extras.push(count(partitions, 'partition', 'partitions'));
      if (slots > 0) extras.push(count(slots, 'float slot', 'float slots'));
      if (locked > 0) extras.push(count(locked, 'locked bone', 'locked bones'));
      setRig(skeleton);
      setSkeletonInfo([`${skeleton.name || 'Skeleton'} · ${skeleton.bones.length} bones`, ...extras].join(' · '));
      setClipInfo(info);
      setLoaded({ skeleton: sk, animation: an });
      try {
        setInspect(parseInspect(await host.InspectAnimation(an)));
      } catch (e) {
        setInspect(null);
        setInspectError(messageOf(e));
      }
      try {
        const shape = host.ExtractedMotion ? parseMotionShape(await host.ExtractedMotion(an, 0, false, true)) : null;
        motionShapeRef.current = shape;
        setMotionShape(shape);
      } catch {
        motionShapeRef.current = null;
        setMotionShape(null);
      }
      moveTo(0);
    } catch (e) {
      setError(messageOf(e));
    } finally {
      setBusy(false);
    }
  };

  const loadRef = useRef(load);
  useEffect(() => { loadRef.current = load; });
  const openedClipRef = useRef(0);
  const onClipRequestHandledRef = useRef(onClipRequestHandled);
  useEffect(() => { onClipRequestHandledRef.current = onClipRequestHandled; });
  useEffect(() => {
    if (!clipRequest || clipRequest.n === openedClipRef.current) return;
    openedClipRef.current = clipRequest.n;
    setSection('playback');
    setPlaying(false);
    setSkeletonPath(clipRequest.skeleton);
    setAnimationPath(clipRequest.animation);
    void loadRef.current(clipRequest.skeleton, clipRequest.animation);
    onClipRequestHandledRef.current?.();
  }, [clipRequest]);

  const browse = async (title: string, set: (path: string) => void) => {
    const picker = getNif();
    if (!picker) return;
    try {
      const path = await picker.BrowseForFile(title, 'Havok (*.hkx)|*.hkx|All files|*.*');
      if (path) set(path);
    } catch (e) {
      setError(messageOf(e));
    }
  };

  const readAndValidateBehavior = async (host: NonNullable<ReturnType<typeof getHkx>>, path: string) => {
    const model = await readBehaviorAuthoring(host, path);
    if (!host.ValidateBehaviorGraph) return { model, validation: model.validation, warning: ' (deep validation is not available in this host build)' };
    try {
      return { model, validation: await validateBehavior(host, path), warning: '' };
    } catch (e) {
      return { model, validation: model.validation, warning: ` (deep validation failed: ${messageOf(e)})` };
    }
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
      loadedBehaviorPathRef.current = target;
      setBehaviorPath(target);
      setBehaviorBaseModel(model);
      setActiveBehaviorClip(null);
      setBehaviorValidation(validation);
      setBehaviorNotice(`Loaded ${model.nodes.length} nodes, ${model.clips.length} clips, ${model.variables.length} variables, ${model.events.length} events.${warning}`);
    } catch (e) {
      loadedBehaviorPathRef.current = '';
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
      loadedBehaviorPathRef.current = savedPath;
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

  const previewBehaviorClip = async (clipIndex: number) => {
    if (!effectiveBehaviorModel) return;
    const clipEntry = effectiveBehaviorModel.clips[clipIndex];
    if (!clipEntry) return;
    setActiveBehaviorClip(clipIndex);
    setSection('playback');
    const clipSpeed = clipEntry.playback_speed && clipEntry.playback_speed > 0 ? clipEntry.playback_speed : 1;
    setSpeed(clipSpeed);

    const animTarget = resolveClipAnimationPath(loadedBehaviorPathRef.current, clipEntry.animation);

    const host = getHkx();
    let nextSk = skeletonPath;
    if (host) {
      const resolved = await autoFillFromHkxFile(host, animTarget, {
        dataFolder: globalDataFolder,
        mo2Folder: globalMo2Instance,
        currentSkeleton: skeletonPath,
        currentAnimation: animTarget,
      });
      if (resolved.skeletonPath) {
        nextSk = resolved.skeletonPath;
        changeSkeletonPath(resolved.skeletonPath);
      }
      if (resolved.bodyNifPath && !bodySpec) {
        setAutoBodyNifPath(resolved.bodyNifPath);
        void showBody(resolved.bodyNifPath, resolved.bodyTextureRoot ?? globalDataFolder);
      }
    }
    changeAnimationPath(animTarget);
    if (nextSk.trim() && animTarget.trim()) {
      await load(nextSk, animTarget);
      setPlaying(true);
    }
  };

  const openSmartHkx = async (given?: string) => {
    const picker = getNif();
    const host = getHkx();
    if (!picker || !host) return;
    try {
      const picked = given ?? await picker.BrowseForFile('Open HKX file (animation, skeleton, ragdoll, behavior, or project)', 'Havok (*.hkx)|*.hkx|All files|*.*');
      if (!picked) return;
      setBusy(true);
      setError('');
      const resolved = await autoFillFromHkxFile(host, picked, {
        dataFolder: globalDataFolder,
        mo2Folder: globalMo2Instance,
        currentSkeleton: skeletonPath,
        currentAnimation: animationPath,
      });
      const nextSk = resolved.skeletonPath ?? skeletonPath;
      const nextAn = resolved.animationPath ?? animationPath;
      if (resolved.skeletonPath) changeSkeletonPath(resolved.skeletonPath);
      if (resolved.animationPath) changeAnimationPath(resolved.animationPath);
      if (resolved.ragdollPath) setAutoRagdollPath(resolved.ragdollPath);
      if (resolved.mapperPath) setAutoMapperPath(resolved.mapperPath);
      if (resolved.projectPath) setAutoProjectPath(resolved.projectPath);
      if (resolved.skeletonNifPath) setAutoSkeletonNifPath(resolved.skeletonNifPath);
      if (resolved.bodyNifPath) {
        setAutoBodyNifPath(resolved.bodyNifPath);
        void showBody(resolved.bodyNifPath, resolved.bodyTextureRoot ?? globalDataFolder);
      }
      setAutoFillNote(resolved.summary);
      if (resolved.behaviorPath) {
        void openBehaviorFile(resolved.behaviorPath);
        if (resolved.kind === 'behavior') setSection('graph');
      }
      if (nextSk.trim() && nextAn.trim()) {
        await load(nextSk, nextAn);
      }
    } catch (e) {
      setError(messageOf(e));
    } finally {
      setBusy(false);
    }
  };

  const stepFrame = (delta: number) => {
    if (!clip || frameStep <= 0) return;
    setPlaying(false);
    moveTo(Math.min(Math.max(frameIndex + delta, 0), clip.frameCount - 1) * frameStep);
  };

  const clipLabel = loaded
    ? `${loaded.animation.split(/[\\/]/).pop() ?? loaded.animation}`
    : (ragdollScene ? 'Ragdoll preview' : '');
  const viewportFrameKey = loaded ? `${loaded.skeleton}|${loaded.animation}` : ragdollScene?.frameKey ?? '';
  const { popped, popError, popOut, dockBack } = useHkxPopoutHost(
    {
      bones: modelBones,
      ragdoll: ragdollScene,
      reference,
      motion,
      bodySpec,
      frameKey: viewportFrameKey,
      clipLabel,
      playing,
      time,
      duration,
      frameIndex,
      frameCount: clip?.frameCount ?? 0,
    },
    {
      togglePlay: () => { if (duration > 0 && !stale) setPlaying(p => !p); },
      stepFrame,
    },
  );

  const autoCharacterPaths = useMemo(() => ({
    skeleton: skeletonPath.trim(),
    ragdoll: autoRagdollPath,
    mapper: autoMapperPath,
    bodyNif: autoBodyNifPath,
    skeletonNif: autoSkeletonNifPath,
    projectHkx: autoProjectPath,
  }), [skeletonPath, autoRagdollPath, autoMapperPath, autoBodyNifPath, autoSkeletonNifPath, autoProjectPath]);

  const bone = localBones?.[selected];

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel nif-modal-wide" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Clock size={16} /> Animation (HKX)</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {unavailable && <div className="papyrus-warn">HKX bridge not available -- run the desktop app (not the browser dev server).</div>}

        {section === 'graph' || section === 'symbols' ? (
          <div className="papyrus-body" style={{ flexDirection: 'column', gap: 8, padding: 10 }}>
            <EditorTabs ariaLabel="HKX tool sections" idPrefix="hkx-section" tabs={HKX_TABS} active={section}
                        onChange={id => setSection(id as HkxSectionTab)} />
            <div style={{ flex: 1, minHeight: 0 }}>
              {section === 'graph' ? (
                <BgsGraphStudio
                  behaviorPath={behaviorPath}
                  onChangeBehaviorPath={setBehaviorPath}
                  onBrowseBehavior={() => { void browse('Select a Havok behavior .hkx', p => { void openBehaviorFile(p); }); }}
                  onOpenBehavior={p => { void openBehaviorFile(p); }}
                  model={effectiveBehaviorModel}
                  baseModel={behaviorBaseModel}
                  validation={behaviorValidation}
                  edits={behaviorEdits}
                  onQueueEdit={queueBehaviorEdit}
                  onDiscardEdits={() => setBehaviorEdits([])}
                  onSaveEdits={(out, ov) => { void saveBehaviorEdits(out, ov); }}
                  onPreviewClip={idx => { void previewBehaviorClip(idx); }}
                  busy={behaviorBusy}
                  disabled={unavailable}
                  notice={behaviorNotice}
                  error={behaviorError}
                />
              ) : (
                <BgsSymbolBrowser
                  model={effectiveBehaviorModel}
                  onQueueEdit={queueBehaviorEdit}
                  disabled={unavailable || behaviorBusy}
                />
              )}
            </div>
          </div>
        ) : (
        <div className="papyrus-body hkx-body">
          <div className="papyrus-form hkx-form">
            <EditorTabs ariaLabel="HKX tool sections" idPrefix="hkx-section" tabs={HKX_TABS} active={section}
                        onChange={id => setSection(id as HkxSectionTab)} />

            <div className="hkx-sidebar-scroll">
              <EditorTabPanel id="playback" idPrefix="hkx-section" active={section === 'playback'}>
                <div className="hkx-section-stack">
                  <div className="hkx-tool-card">
                    <div className="hkx-tool-body">
                      <button
                        className="papyrus-run hkx-load-btn"
                        disabled={busy || unavailable}
                        onClick={() => { void openSmartHkx(); }}
                        title="Open any .hkx file and auto-fill skeleton, animation, body mesh, and related paths"
                      >
                        <FolderOpen size={14} /> Open HKX File…
                      </button>
                      <DataFilePicker extensions={['.hkx']} kind="HKX" disabled={busy || unavailable} onError={setError}
                        onOpen={file => openSmartHkx(file.diskPath)} />
                      {autoFillNote && <div className="nif-geo-info">{autoFillNote}</div>}
                      <label className="papyrus-field">
                        <span>Skeleton (.hkx)</span>
                        <div className="papyrus-input-row">
                          <input value={skeletonPath} onChange={e => changeSkeletonPath(e.target.value)} placeholder="Path to a skeleton .hkx" />
                          <button className="sidebar-action-btn" disabled={unavailable}
                            onClick={() => browse('Select a skeleton .hkx', changeSkeletonPath)}>Browse…</button>
                        </div>
                      </label>
                      <label className="papyrus-field">
                        <span>Animation (.hkx)</span>
                        <div className="papyrus-input-row">
                          <input value={animationPath} onChange={e => changeAnimationPath(e.target.value)} placeholder="Path to an animation .hkx" />
                          <button className="sidebar-action-btn" disabled={unavailable}
                            onClick={() => browse('Select an animation .hkx', changeAnimationPath)}>Browse…</button>
                        </div>
                      </label>
                      <button className="papyrus-run hkx-load-btn" onClick={() => { void load(); }}
                        disabled={busy || unavailable || !skeletonPath.trim() || !animationPath.trim()}>
                        <Play size={14} /> {busy ? 'Loading…' : 'Load clip'}
                      </button>
                      {skeletonInfo && <div className="nif-geo-info">{skeletonInfo}</div>}
                      {clipInfo && <div className={clipInfo.skeleton_match === 'match' ? 'nif-geo-info' : 'papyrus-warn'}>{matchNote(clipInfo)}</div>}
                      {inspect && <div className="nif-geo-info">{inspect.kind} · {inspect.track_count} tracks · annotations {inspect.annotation_count}</div>}
                      {inspect && inspect.annotation_count > 0 && <div className="nif-geo-info">{annotationSummary(inspect)}</div>}
                      {inspectError && <div className="papyrus-warn">Clip inspection failed: {inspectError}</div>}
                      {body && textureMisses.length > 0 && (
                        <div className="papyrus-warn">
                          {textureMisses.length} body texture(s) were not found under the Data folder and are shown untextured (loose textures in other MO2 mods are not searched): {textureMisses.join(', ')}
                        </div>
                      )}
                      {loaded && <div className="nif-geo-info">Loaded {loaded.skeleton} + {loaded.animation}</div>}
                      {stale && <div className="papyrus-warn">Paths changed since load. The preview still shows the loaded pair; click Load clip to update it.</div>}
                    </div>
                  </div>

                  {clip && (
                    <div className="hkx-tool-card">
                      <div className="hkx-timeline">
                        <div className="nif-geo-info">{clip.duration.toFixed(3)} s · {clip.frameCount} frames</div>
                        <input type="range" aria-label="Time" min={0} max={clip.duration} step="any" value={time}
                          onChange={e => { setPlaying(false); moveTo(Number(e.target.value)); }} />
                        <div className="hkx-controls">
                          <button className="sidebar-action-btn" title="Step back one frame" onClick={() => stepFrame(-1)}>
                            <ChevronLeft size={14} />
                          </button>
                          <button className="sidebar-action-btn" disabled={duration <= 0 || stale} onClick={() => setPlaying(p => !p)}>
                            {playing ? 'Pause' : <><Play size={13} /> Play</>}
                          </button>
                          <button className="sidebar-action-btn" title="Step forward one frame" onClick={() => stepFrame(1)}>
                            <ChevronRight size={14} />
                          </button>
                          <label className="hkx-check">
                            Speed
                            <select value={speed} aria-label="Playback speed" onChange={e => setSpeed(normalizeSpeed(Number(e.target.value)))}>
                              {PLAYBACK_SPEEDS.map(value => <option key={value} value={value}>{value}x</option>)}
                            </select>
                          </label>
                          <span className="hkx-time">{time.toFixed(3)} s · frame {frameIndex}</span>
                        </div>
                      </div>
                    </div>
                  )}

                  {localBones && (
                    <div className="hkx-tool-card">
                      <div className="nif-geo-info">Bones (local pose at this time)</div>
                      <ul className="hkx-bones">
                        {localBones.map((b, i) => (
                          <li key={i}>
                            <button className={i === selected ? 'active' : ''} onClick={() => setSelected(i)}>{b.name}</button>
                          </li>
                        ))}
                      </ul>
                      {bone && (
                        <div className="hkx-bone-detail">
                          <div>{bone.name}</div>
                          <div>translation: {fmt(bone.translation)}</div>
                          <div>rotation (x, y, z, w): {fmt(bone.rotation)}</div>
                        </div>
                      )}
                    </div>
                  )}

                  {rig && (rig.partitions?.length ?? 0) > 0 && (
                    <div className="hkx-tool-card">
                      <div className="nif-geo-info">Partitions</div>
                      <ul className="hkx-bones">
                        {(rig.partitions ?? []).map((p, i) => (
                          <li key={i}>{p.named ? p.name : `partition ${i}`} · bones {p.start_bone}–{p.start_bone + p.num_bones - 1}</li>
                        ))}
                      </ul>
                    </div>
                  )}

                  {rig && (rig.float_slots?.length ?? 0) > 0 && (
                    <div className="hkx-tool-card">
                      <div className="nif-geo-info">Float slots</div>
                      <ul className="hkx-bones">
                        {(rig.float_slots ?? []).map((s, i) => (
                          <li key={i}>{s.named ? s.name : `slot ${i}`}</li>
                        ))}
                      </ul>
                    </div>
                  )}

                  <BgsClipBrowser
                    model={effectiveBehaviorModel}
                    activeClipIndex={activeBehaviorClip}
                    onSelectClip={idx => { void previewBehaviorClip(idx); }}
                    onLiveSpeedChange={nextSpeed => setSpeed(nextSpeed)}
                    onQueueEdit={queueBehaviorEdit}
                    disabled={unavailable || busy}
                  />

                  <HkxAnimationIndexTools host={getHkx()} disabled={unavailable}
                    defaultDataFolder={globalDataFolder} defaultMo2Instance={globalMo2Instance}
                    onPickSkeleton={changeSkeletonPath} onPickAnimation={changeAnimationPath} onPickBody={showBody} />
                </div>
              </EditorTabPanel>

              <EditorTabPanel id="character" idPrefix="hkx-section" active={section === 'character'}>
                <div className="hkx-section-stack">
                  <HkxCharacterTools host={getHkx()} disabled={unavailable}
                    defaultDataFolder={globalDataFolder} defaultMo2Instance={globalMo2Instance}
                    autoPaths={autoCharacterPaths} />
                  <HkxRagdollTools host={getHkx()} disabled={unavailable} onScene={setRagdollScene} poseBones={modelBones}
                    initialPath={autoRagdollPath} />
                  <HkxSceneTools host={getHkx()} initialPath={animationPath.trim() || skeletonPath.trim()} disabled={unavailable} />
                </div>
              </EditorTabPanel>

              <EditorTabPanel id="subgraph" idPrefix="hkx-section" active={section === 'subgraph'}>
                <div className="hkx-section-stack">
                  <HkxSubgraphTools host={getHkx()} initialPlugin="" initialDataFolder=""
                    defaultDataFolder={globalDataFolder} defaultMo2Instance={globalMo2Instance} disabled={unavailable} />
                  <HkxChainTools host={getHkx()} disabled={unavailable}
                    defaultDataFolder={globalDataFolder} defaultMo2Instance={globalMo2Instance}
                    initialPath={autoProjectPath || animationPath.trim() || skeletonPath.trim()} />
                  <HkxSweepTools host={getHkx()} disabled={unavailable}
                    defaultDataFolder={globalDataFolder} defaultMo2Instance={globalMo2Instance} />
                </div>
              </EditorTabPanel>

              <EditorTabPanel id="inspect" idPrefix="hkx-section" active={section === 'inspect'}>
                <div className="hkx-section-stack">
                  <HkxBgsTools host={getHkx()} initialPath={animationPath.trim() || skeletonPath.trim()}
                    skeletonPath={skeletonPath.trim()} animationPath={animationPath.trim()} disabled={unavailable} />
                  <HkxInspectTools host={getHkx()} initialPath={animationPath.trim() || skeletonPath.trim()} disabled={unavailable} />
                  <HkxTrackTable host={getHkx()} clipPath={animationPath.trim()} skeletonPath={skeletonPath.trim()} disabled={unavailable} />
                  <HkxTimelineTools host={getHkx()} initialPath={animationPath.trim()} disabled={unavailable} />
                </div>
              </EditorTabPanel>

              <EditorTabPanel id="convert" idPrefix="hkx-section" active={section === 'convert'}>
                <div className="hkx-section-stack">
                  <HkxGltfSavePanel host={getHkx()} skeletonPath={skeletonPath.trim()} templatePath={animationPath.trim()} disabled={unavailable} />
                  <HkxConvertTools host={getHkx()} initialPath={animationPath.trim() || skeletonPath.trim()} disabled={unavailable} />
                </div>
              </EditorTabPanel>
            </div>
          </div>

          <div className="papyrus-output hkx-output">
            {error && (
              <div className="papyrus-banner error">
                <XCircle size={15} />
                <span className="papyrus-banner-text">{error}</span>
              </div>
            )}
            {popError && (
              <div className="papyrus-banner error">
                <XCircle size={15} />
                <span className="papyrus-banner-text">{popError}</span>
              </div>
            )}
            {popped ? (
              <div className="nif-view-empty">
                <span>The animation viewport is open in its own window.</span>
                <button className="papyrus-copy" onClick={dockBack}><PanelTopClose size={13} /> Dock back</button>
              </div>
            ) : (
              <div className="cell-view-stage">
                {modelBones || ragdollScene?.bodies.length
                  ? <HkxViewport bones={modelBones} ragdoll={ragdollScene} body={body} reference={reference} motion={motion}
                      frameKey={viewportFrameKey} />
                  : <div className="nif-view-empty">{unavailable ? 'HKX bridge unavailable.' : 'Click Open HKX File… to auto-fill and preview, or pick a skeleton and animation.'}</div>}
                <button className="papyrus-copy cell-popout-btn" onClick={popOut} title="Open the 3D animation viewport in its own window">
                  <ExternalLink size={13} /> Pop out
                </button>
              </div>
            )}
          </div>
        </div>
        )}
      </div>
    </div>
  );
}
