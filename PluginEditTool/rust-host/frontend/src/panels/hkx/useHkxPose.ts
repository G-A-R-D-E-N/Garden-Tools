import { useCallback, useEffect, useMemo, useRef, useState, type RefObject } from 'react';
import { getHkx, type HkxBone } from '../../core/backend';
import { advanceTime, playbackRate } from '../../util/playbackSpeed';
import { parseMotionAt, type MotionPose, type MotionShape, type MotionState } from '../../util/rootMotionView';
import { useIsPaneActive } from '../../shell/workbenchContext';
import { messageOf, parseBoth, type ClipHandle, type ClipInfo } from './hkxPanelParsing';

interface MotionAt { pose: MotionPose; frame: number; frameCount: number }

function motionAtOf(pose: MotionPose | null, at: number, duration: number, frameCount: number): MotionAt | null {
  if (!pose) return null;
  const step = frameCount > 1 ? duration / (frameCount - 1) : 0;
  return { pose, frame: step > 0 ? Math.round(at / step) : 0, frameCount };
}

function timelineOf(clip: ClipInfo | null, time: number, speed: number) {
  const duration = clip?.duration ?? 0;
  const frameStep = clip && clip.frameCount > 1 ? clip.duration / (clip.frameCount - 1) : 0;
  return { duration, frameStep, rate: playbackRate(frameStep, speed), frameIndex: frameStep > 0 ? Math.round(time / frameStep) : 0 };
}

function usePlaybackLoop(playing: boolean, duration: number, rate: number, timeRef: RefObject<number>, moveTo: (next: number) => void) {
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
  }, [paneActive, playing, duration, rate, timeRef, moveTo]);
}

export function useHkxPose(setError: (message: string) => void) {
  const [clip, setClip] = useState<ClipInfo | null>(null);
  const [time, setTime] = useState(0);
  const [playing, setPlaying] = useState(false);
  const [speed, setSpeed] = useState(1);
  const [modelBones, setModelBones] = useState<HkxBone[] | null>(null);
  const [localBones, setLocalBones] = useState<HkxBone[] | null>(null);
  const [motionShape, setMotionShape] = useState<MotionShape | null>(null);
  const [motionAt, setMotionAt] = useState<MotionAt | null>(null);

  const clipRef = useRef<ClipHandle | null>(null);
  const wantedRef = useRef(0);
  const timeRef = useRef(0);
  const poseBusyRef = useRef(false);
  const motionShapeRef = useRef<MotionShape | null>(null);

  const { duration, frameStep, rate, frameIndex } = timelineOf(clip, time, speed);
  const motion = useMemo<MotionState | null>(
    () => (motionShape && motionAt
      ? { shape: motionShape, at: motionAt.pose, frame: motionAt.frame, frameCount: motionAt.frameCount, playing } : null),
    [motionShape, motionAt, playing]);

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
          if (wantsMotion && motionPose !== undefined) setMotionAt(motionAtOf(motionPose, at, both.duration, both.frame_count));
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
  }, [setError]);

  const moveTo = useCallback((next: number) => {
    timeRef.current = next;
    wantedRef.current = next;
    setTime(next);
    void pump();
  }, [pump]);

  usePlaybackLoop(playing, duration, rate, timeRef, moveTo);

  const begin = () => {
    clipRef.current = null;
    setPlaying(false);
    setClip(null);
    setModelBones(null);
    setLocalBones(null);
    motionShapeRef.current = null;
    setMotionShape(null);
    setMotionAt(null);
  };

  const attach = (handle: ClipHandle) => { clipRef.current = handle; };

  const shapeMotion = (shape: MotionShape | null) => {
    motionShapeRef.current = shape;
    setMotionShape(shape);
  };

  const stepFrame = (delta: number) => {
    if (!clip || frameStep <= 0) return;
    setPlaying(false);
    moveTo(Math.min(Math.max(frameIndex + delta, 0), clip.frameCount - 1) * frameStep);
  };

  return {
    clip, time, playing, setPlaying, speed, setSpeed, modelBones, localBones, motion, duration, frameIndex,
    moveTo, stepFrame, begin, attach, shapeMotion,
  };
}
