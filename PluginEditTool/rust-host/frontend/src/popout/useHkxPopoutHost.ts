import { useCallback, useEffect, useRef, useState } from 'react';
import type { HkxBone } from '../core/backend';
import type { RagdollScene } from '../panels/hkx/skeleton/hkxRagdollScene';
import type { MotionState } from '../util/rootMotionView';
import {
  buildHkxPopoutUrl,
  HKX_POPOUT_WINDOW_NAME,
  hkxPopoutChannelName,
  isHkxPopoutIntent,
  type HkxBodySpec,
  type HkxMainMessage,
} from './hkxPopoutProtocol';
import { currentHostToken } from './popoutHostToken';
import { newPopoutChannelId, openPopoutWindow } from './popoutWindow';

export interface HkxPopoutSource {
  bones: HkxBone[] | null;
  ragdoll: RagdollScene | null;
  reference: HkxBone[] | null;
  motion: MotionState | null;
  bodySpec: HkxBodySpec | null;
  frameKey: string;
  clipLabel: string;
  playing: boolean;
  time: number;
  duration: number;
  frameIndex: number;
  frameCount: number;
}

export interface HkxPopoutActions {
  togglePlay: () => void;
  stepFrame: (delta: number) => void;
}

export function useHkxPopoutHost(source: HkxPopoutSource, actions: HkxPopoutActions) {
  const [popped, setPopped] = useState(false);
  const [popError, setPopError] = useState('');
  const [channelId] = useState(newPopoutChannelId);
  const latest = useRef({ source, actions });
  const channelRef = useRef<BroadcastChannel | null>(null);

  useEffect(() => {
    latest.current = { source, actions };
  });

  const postScene = useCallback((ch: BroadcastChannel | null) => {
    if (!ch) return;
    const s = latest.current.source;
    const msg: HkxMainMessage = {
      kind: 'scene',
      bones: s.bones,
      ragdoll: s.ragdoll,
      reference: s.reference,
      motion: s.motion,
      bodySpec: s.bodySpec,
      frameKey: s.frameKey,
      clipLabel: s.clipLabel,
      playing: s.playing,
      time: s.time,
      duration: s.duration,
      frameIndex: s.frameIndex,
      frameCount: s.frameCount,
    };
    ch.postMessage(msg);
  }, []);

  useEffect(() => {
    if (typeof BroadcastChannel === 'undefined') return;
    const ch = new BroadcastChannel(hkxPopoutChannelName(channelId));
    channelRef.current = ch;
    ch.onmessage = (event: MessageEvent) => {
      const value = event.data;
      if (!isHkxPopoutIntent(value)) return;
      if (value.kind === 'hello') {
        setPopped(true);
        postScene(ch);
      } else if (value.kind === 'bye') {
        setPopped(false);
      } else if (value.kind === 'togglePlay') {
        latest.current.actions.togglePlay();
      } else if (value.kind === 'stepFrame') {
        latest.current.actions.stepFrame(value.delta);
      }
    };
    return () => {
      ch.postMessage({ kind: 'close' } satisfies HkxMainMessage);
      ch.close();
      channelRef.current = null;
    };
  }, [postScene, channelId]);

  useEffect(() => {
    if (!popped) return;
    postScene(channelRef.current);
  }, [
    popped,
    postScene,
    source.bones,
    source.ragdoll,
    source.reference,
    source.motion,
    source.bodySpec,
    source.frameKey,
    source.clipLabel,
    source.playing,
    source.time,
    source.duration,
    source.frameIndex,
    source.frameCount,
  ]);

  const popOut = useCallback(() => {
    try {
      openPopoutWindow(buildHkxPopoutUrl(window.location, currentHostToken(), channelId), `${HKX_POPOUT_WINDOW_NAME}-${channelId}`);
      setPopError('');
    } catch (e) {
      setPopError('Could not open the pop-out window: ' + (e instanceof Error ? e.message : String(e)));
    }
  }, [channelId]);

  const dockBack = useCallback(() => {
    channelRef.current?.postMessage({ kind: 'close' } satisfies HkxMainMessage);
    setPopped(false);
  }, []);

  return { popped, popError, popOut, dockBack };
}
