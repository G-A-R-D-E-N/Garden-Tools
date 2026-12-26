import { useEffect, useRef } from 'react';
import { getHkx, getNif } from '../../core/backend';
import { autoFillFromHkxFile } from './hkxAutoFill';
import { messageOf, type HkxSectionTab } from './hkxPanelParsing';
import type { useHkxBehavior } from './useHkxBehavior';
import type { useHkxBody } from './useHkxBody';
import type { useHkxAutoPaths, useHkxSettings } from './useHkxPaths';

interface OpenContext {
  skeletonPath: string;
  animationPath: string;
  changeSkeletonPath: (path: string) => void;
  changeAnimationPath: (path: string) => void;
  settings: ReturnType<typeof useHkxSettings>;
  behavior: ReturnType<typeof useHkxBehavior>;
  bodyState: ReturnType<typeof useHkxBody>;
  auto: ReturnType<typeof useHkxAutoPaths>;
  load: (skeleton: string, animation: string) => Promise<void>;
  setSection: (section: HkxSectionTab) => void;
  setSpeed: (speed: number) => void;
  setPlaying: (playing: boolean) => void;
  setBusy: (busy: boolean) => void;
  setError: (message: string) => void;
}

type HkxHost = NonNullable<ReturnType<typeof getHkx>>;
type Resolved = Awaited<ReturnType<typeof autoFillFromHkxFile>>;

const autoFill = (ctx: OpenContext, host: HkxHost, path: string, currentAnimation: string) =>
  autoFillFromHkxFile(host, path, {
    dataFolder: ctx.settings.globalDataFolder,
    mo2Folder: ctx.settings.globalMo2Instance,
    currentSkeleton: ctx.skeletonPath,
    currentAnimation,
  });

const showResolvedBody = async (
  ctx: OpenContext,
  { bodyNifPath, bodyTextureRoot, folderBody }: Resolved,
  bodyReq: { current: number },
) => {
  const req = ++bodyReq.current;
  if (!bodyNifPath || await ctx.bodyState.showBody(bodyNifPath, bodyTextureRoot ?? ctx.settings.globalDataFolder)) return;
  if (req !== bodyReq.current) return;
  const next = await folderBody?.();
  if (!next || req !== bodyReq.current) return;
  ctx.auto.setAutoBodyNifPath(next.path);
  await ctx.bodyState.showBody(next.path, next.textureRoot);
};

async function previewClip(ctx: OpenContext, clipIndex: number, bodyReq: { current: number }) {
  const { behavior, bodyState, auto } = ctx;
  const clipEntry = behavior.effectiveBehaviorModel?.clips[clipIndex];
  if (!clipEntry) return;
  const animTarget = behavior.resolveClipAnimation(clipEntry.animation);
  if (animTarget === null) {
    ctx.setError('Still reading the behavior project. Preview the clip again in a moment.');
    return;
  }
  behavior.setActiveBehaviorClip(clipIndex);
  ctx.setSection('playback');
  const clipSpeed = clipEntry.playback_speed && clipEntry.playback_speed > 0 ? clipEntry.playback_speed : 1;
  ctx.setSpeed(clipSpeed);

  const host = getHkx();
  let nextSk = ctx.skeletonPath;
  if (host) {
    const resolved = await autoFill(ctx, host, animTarget, animTarget);
    if (resolved.skeletonPath) {
      nextSk = resolved.skeletonPath;
      ctx.changeSkeletonPath(resolved.skeletonPath);
    }
    if (resolved.bodyNifPath && !bodyState.bodySpec) {
      auto.setAutoBodyNifPath(resolved.bodyNifPath);
      void showResolvedBody(ctx, resolved, bodyReq);
    }
  }
  ctx.changeAnimationPath(animTarget);
  if (nextSk.trim() && animTarget.trim()) {
    await ctx.load(nextSk, animTarget);
    ctx.setPlaying(true);
  }
}

function applyResolved(ctx: OpenContext, resolved: Resolved, bodyReq: { current: number }) {
  if (resolved.skeletonPath) ctx.changeSkeletonPath(resolved.skeletonPath);
  if (resolved.animationPath) ctx.changeAnimationPath(resolved.animationPath);
  ctx.auto.applyAuto(resolved);
  void showResolvedBody(ctx, resolved, bodyReq);
  if (resolved.behaviorPath) {
    void ctx.behavior.openBehaviorFile(resolved.behaviorPath);
    if (resolved.kind === 'behavior') ctx.setSection('graph');
  }
}

async function openSmart(ctx: OpenContext, given: string | undefined, bodyReq: { current: number }) {
  const picker = getNif();
  const host = getHkx();
  if (!picker || !host) return;
  try {
    const picked = given ?? await picker.BrowseForFile('Open HKX file (animation, skeleton, ragdoll, behavior, or project)', 'Havok (*.hkx)|*.hkx|All files|*.*');
    if (!picked) return;
    ctx.setBusy(true);
    ctx.setError('');
    const resolved = await autoFill(ctx, host, picked, ctx.animationPath);
    const nextSk = resolved.skeletonPath ?? ctx.skeletonPath;
    const nextAn = resolved.animationPath ?? ctx.animationPath;
    applyResolved(ctx, resolved, bodyReq);
    if (nextSk.trim() && nextAn.trim()) {
      await ctx.load(nextSk, nextAn);
    }
  } catch (e) {
    ctx.setError(messageOf(e));
  } finally {
    ctx.setBusy(false);
  }
}

export function useHkxOpeners(ctx: OpenContext) {
  const bodyReq = useRef(0);
  const browse = async (title: string, set: (path: string) => void) => {
    const picker = getNif();
    if (!picker) return;
    try {
      const path = await picker.BrowseForFile(title, 'Havok (*.hkx)|*.hkx|All files|*.*');
      if (path) set(path);
    } catch (e) {
      ctx.setError(messageOf(e));
    }
  };

  return {
    browse,
    previewBehaviorClip: (clipIndex: number) => previewClip(ctx, clipIndex, bodyReq),
    openSmartHkx: (given?: string) => openSmart(ctx, given, bodyReq),
  };
}

export function useClipRequest<T extends { n: number }>(clipRequest: T | null, onHandled: (() => void) | undefined, open: (request: T) => void) {
  const openRef = useRef(open);
  useEffect(() => { openRef.current = open; });
  const openedClipRef = useRef(0);
  const onHandledRef = useRef(onHandled);
  useEffect(() => { onHandledRef.current = onHandled; });
  useEffect(() => {
    if (!clipRequest || clipRequest.n === openedClipRef.current) return;
    openedClipRef.current = clipRequest.n;
    openRef.current(clipRequest);
    onHandledRef.current?.();
  }, [clipRequest]);
}
