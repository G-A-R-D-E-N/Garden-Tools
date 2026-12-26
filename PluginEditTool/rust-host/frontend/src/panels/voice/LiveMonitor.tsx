import { useCallback, useEffect, useRef, useState } from 'react';
import type { VoiceHost } from '../../core/hosts/voice';
import { base64ToPcm, pcmToBase64, startMonitor } from './recorder';
import { useStored, useTask } from './voiceHooks';
import { StatusLine } from './voiceShared';

export default function LiveMonitor({ voice, chain, skipped }: { voice: VoiceHost; chain: string; skipped: boolean }) {
  const [deviceId] = useStored('device', '');
  const [on, setOn] = useState(false);
  const active = useRef<{ stop: () => void } | null>(null);
  const starting = useRef(false);
  const mounted = useRef(true);
  const latest = useRef(chain);
  useEffect(() => { latest.current = chain; }, [chain]);
  const { busy, status, run } = useTask();

  const stop = useCallback(() => {
    active.current?.stop();
    active.current = null;
    setOn(false);
  }, []);

  useEffect(() => {
    mounted.current = true;
    return () => {
      mounted.current = false;
      active.current?.stop();
      active.current = null;
    };
  }, []);

  const start = () => run(async () => {
    if (active.current || starting.current) return;
    starting.current = true;
    try {
      const started = await startMonitor(
        deviceId,
        async (pcm, rate, restart) =>
          base64ToPcm((await voice.MonitorBlock(pcmToBase64(pcm), rate, latest.current, restart)).pcmBase64),
        error => {
          stop();
          void run(async () => { throw error; });
        },
      );
      if (!mounted.current) {
        started.stop();
        return;
      }
      active.current = started;
      setOn(true);
    } finally {
      starting.current = false;
    }
  });

  return (
    <div className="voice-live">
      <div className="voice-actions">
        {on
          ? <button type="button" className="audio-run" onClick={stop}>Stop monitoring</button>
          : <button type="button" className="sidebar-action-btn" disabled={busy} onClick={start}>Monitor microphone</button>}
        <span className="voice-muted">
          Use headphones. Expect about a quarter second of delay; echo and reverb tails are cut after 3 s.
        </span>
      </div>
      {skipped && <div className="voice-muted">Speed, Normalize and VST3 plugins are not applied while monitoring.</div>}
      <StatusLine status={status} />
    </div>
  );
}
