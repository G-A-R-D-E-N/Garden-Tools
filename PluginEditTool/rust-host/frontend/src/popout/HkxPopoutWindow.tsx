import { useEffect, useRef, useState } from 'react';
import { ChevronLeft, ChevronRight, Clock, PanelTopClose, Pause, Play } from 'lucide-react';
import { getNif, type HkxBone } from '../core/backend';
import HkxViewport, { type HkxBody } from '../panels/hkx/HkxViewport';
import { loadSkinnedBody } from '../panels/hkx/hkxBody';
import type { RagdollScene } from '../panels/hkx/skeleton/hkxRagdollScene';
import type { MotionState } from '../util/rootMotionView';
import {
  hkxPopoutChannelName,
  isHkxMainMessage,
  type HkxBodySpec,
  type HkxPopoutIntent,
} from './hkxPopoutProtocol';
import { closePopoutWindow, onPopoutWindowClosing, readPopoutChannelId } from './popoutWindow';
import './CellPopoutWindow.css';

export default function HkxPopoutWindow() {
  const [bones, setBones] = useState<HkxBone[] | null>(null);
  const [ragdoll, setRagdoll] = useState<RagdollScene | null>(null);
  const [reference, setReference] = useState<HkxBone[] | null>(null);
  const [motion, setMotion] = useState<MotionState | null>(null);
  const [bodySpec, setBodySpec] = useState<HkxBodySpec | null>(null);
  const [body, setBody] = useState<HkxBody | null>(null);
  const [frameKey, setFrameKey] = useState('');
  const [clipLabel, setClipLabel] = useState('');
  const [playing, setPlaying] = useState(false);
  const [time, setTime] = useState(0);
  const [duration, setDuration] = useState(0);
  const [frameIndex, setFrameIndex] = useState(0);
  const [frameCount, setFrameCount] = useState(0);
  const channelRef = useRef<BroadcastChannel | null>(null);

  useEffect(() => {
    if (typeof BroadcastChannel === 'undefined') return;
    const channelName = hkxPopoutChannelName(readPopoutChannelId(window.location.hash));
    const ch = new BroadcastChannel(channelName);
    channelRef.current = ch;
    ch.onmessage = (event: MessageEvent) => {
      const value = event.data;
      if (!isHkxMainMessage(value)) return;
      if (value.kind === 'close') {
        closePopoutWindow();
        return;
      }
      setBones(value.bones);
      setRagdoll(value.ragdoll);
      setReference(value.reference);
      setMotion(value.motion);
      setBodySpec(value.bodySpec);
      setFrameKey(value.frameKey);
      setClipLabel(value.clipLabel);
      setPlaying(value.playing);
      setTime(value.time);
      setDuration(value.duration);
      setFrameIndex(value.frameIndex);
      setFrameCount(value.frameCount);
    };
    ch.postMessage({ kind: 'hello' } satisfies HkxPopoutIntent);
    const bye = () => ch.postMessage({ kind: 'bye' } satisfies HkxPopoutIntent);
    window.addEventListener('pagehide', bye);
    const offClosing = onPopoutWindowClosing(bye);
    return () => {
      offClosing();
      window.removeEventListener('pagehide', bye);
      bye();
      ch.close();
      channelRef.current = null;
    };
  }, []);

  useEffect(() => {
    let live = true;
    const nif = getNif();
    if (!bodySpec || !nif) return;
    void loadSkinnedBody(nif, bodySpec.nifPath, bodySpec.textureRoot, () => undefined)
      .then(loaded => { if (live) setBody(loaded); })
      .catch(() => { if (live) setBody(null); });
    return () => { live = false; };
  }, [bodySpec]);

  useEffect(() => {
    const onKey = (event: KeyboardEvent) => {
      if (event.key !== 'F11') return;
      event.preventDefault();
      const toggle = document.fullscreenElement ? document.exitFullscreen() : document.documentElement.requestFullscreen();
      void toggle.catch(() => undefined);
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);

  const send = (intent: HkxPopoutIntent) => channelRef.current?.postMessage(intent);
  const dockBack = () => {
    send({ kind: 'bye' });
    closePopoutWindow();
  };

  const statusText = clipLabel
    ? `${clipLabel}${duration > 0 ? ` · ${time.toFixed(2)}s / ${duration.toFixed(2)}s (frame ${frameIndex}/${Math.max(0, frameCount - 1)})` : ''}`
    : 'Waiting for Animation (HKX) panel…';

  return (
    <div className="cell-popout-root">
      <div className="cell-popout-bar">
        <span className="cell-popout-title"><Clock size={14} /> Animation viewport</span>
        <span className="cell-popout-status">{statusText}</span>
        {duration > 0 && (
          <>
            <button className="papyrus-copy" onClick={() => send({ kind: 'stepFrame', delta: -1 })} title="Step back one frame">
              <ChevronLeft size={13} />
            </button>
            <button className="papyrus-copy" onClick={() => send({ kind: 'togglePlay' })} title={playing ? 'Pause' : 'Play'}>
              {playing ? <><Pause size={13} /> Pause</> : <><Play size={13} /> Play</>}
            </button>
            <button className="papyrus-copy" onClick={() => send({ kind: 'stepFrame', delta: 1 })} title="Step forward one frame">
              <ChevronRight size={13} />
            </button>
          </>
        )}
        <button className="papyrus-copy" onClick={dockBack} title="Return the viewport to the Animation panel">
          <PanelTopClose size={13} /> Dock back
        </button>
      </div>
      <div className="cell-popout-stage">
        {bones || ragdoll?.bodies.length
          ? <HkxViewport bones={bones} ragdoll={ragdoll} body={bodySpec ? body : null} reference={reference} motion={motion} frameKey={frameKey} />
          : <div className="nif-view-empty">Open an HKX file in the main window to preview it here.</div>}
      </div>
    </div>
  );
}
