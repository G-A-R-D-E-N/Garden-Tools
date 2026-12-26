import { useCallback, useEffect, useRef, useState } from 'react';
import type { VoiceHost } from '../../core/hosts/voice';
import { MAX_RECORDING_SAMPLES, pcmToBase64, startCapture, type Capture, type Take } from './recorder';
import { useStored, useTask } from './voiceHooks';
import { OverwriteBox, PathField, StatusLine, WAV_OUT_FILTER } from './voiceShared';

async function listInputs(): Promise<MediaDeviceInfo[]> {
  const devices = await navigator.mediaDevices?.enumerateDevices?.();
  return (devices ?? []).filter(d => d.kind === 'audioinput' && d.deviceId);
}

export default function RecorderTab({ voice, take, setTake, onEdit }: {
  voice: VoiceHost;
  take: Take | null;
  setTake: (take: Take | null) => void;
  onEdit: (path: string) => void;
}) {
  const [devices, setDevices] = useState<MediaDeviceInfo[]>([]);
  const [deviceId, setDeviceId] = useStored('device', '');
  const [output, setOutput] = useStored('recordOutput', '');
  const [overwrite, setOverwrite] = useState(false);
  const [recording, setRecording] = useState(false);
  const [progress, setProgress] = useState({ seconds: 0, peak: 0 });
  const [saved, setSaved] = useState('');
  const [playback, setPlayback] = useState('');
  const capture = useRef<Capture | null>(null);
  const starting = useRef(false);
  const mounted = useRef(true);
  const { busy, status, run } = useTask();

  const refreshDevices = useCallback(() => {
    void listInputs().then(found => { if (mounted.current) setDevices(found); }, () => {});
  }, []);

  const stop = useCallback(() => {
    const active = capture.current;
    if (!active) return;
    capture.current = null;
    setTake(active.stop());
    setRecording(false);
  }, [setTake]);

  useEffect(() => {
    mounted.current = true;
    refreshDevices();
    return () => {
      mounted.current = false;
      const active = capture.current;
      capture.current = null;
      if (active) setTake(active.stop());
    };
  }, [refreshDevices, setTake]);

  const knownDevice = devices.some(d => d.deviceId === deviceId);

  const start = () => run(async () => {
    if (capture.current || starting.current) return;
    starting.current = true;
    try {
      let rate = 0;
      // A stored microphone that is gone records from the default, as the selector shows.
      const wanted = devices.length && !knownDevice ? '' : deviceId;
      const started = await startCapture(wanted, (samples, peak) => {
        if (rate) setProgress({ seconds: samples / rate, peak });
        if (samples >= MAX_RECORDING_SAMPLES) stop();
      });
      rate = started.sampleRate;
      if (!mounted.current) {
        started.stop();
        return;
      }
      capture.current = started;
      setTake(null);
      setSaved('');
      setPlayback('');
      setProgress({ seconds: 0, peak: 0 });
      setRecording(true);
      refreshDevices();
    } finally {
      starting.current = false;
    }
  });

  const save = () => run(async () => {
    if (!take) return;
    const reply = await voice.SaveRecording(pcmToBase64(take.pcm), take.sampleRate, 1, output.trim(), overwrite);
    setSaved(reply.outputPath);
    return `Saved ${reply.outputPath}`;
  });

  const play = () => run(async () => {
    const preview = await voice.ProcessSound(saved, '{"effects":[]}');
    setPlayback(preview.dataUrl);
  });

  return (
    <div className="voice-single">
      <label className="audio-field">
        <span>Microphone</span>
        <select value={knownDevice ? deviceId : ''} disabled={recording}
                onChange={e => setDeviceId(e.target.value)}>
          <option value="">System default</option>
          {devices.map((d, i) => <option key={d.deviceId} value={d.deviceId}>{d.label || `Input ${i + 1}`}</option>)}
        </select>
      </label>
      <div className="voice-actions">
        {recording
          ? <button type="button" className="audio-run" onClick={stop}>Stop</button>
          : <button type="button" className="audio-run" disabled={busy} onClick={start}>Record</button>}
        <meter aria-label="Input level" min={0} max={1} value={recording ? progress.peak : 0} />
        <span className="voice-muted">{progress.seconds.toFixed(1)} s</span>
      </div>
      {take && (
        <>
          <div className="voice-muted">
            Take: {(take.pcm.length / take.sampleRate).toFixed(1)} s, {take.sampleRate} Hz mono
          </div>
          <PathField label="Output .wav" value={output} onChange={setOutput}
                     browse={{ kind: 'save', title: 'Save recording as', filter: WAV_OUT_FILTER }} />
          <OverwriteBox checked={overwrite} onChange={setOverwrite} />
          <div className="voice-actions">
            <button type="button" className="audio-run" disabled={busy || !take.pcm.length || !output.trim()} onClick={save}>Save take</button>
            {saved && <button type="button" className="sidebar-action-btn" disabled={busy} onClick={play}>Play</button>}
            {saved && <button type="button" className="sidebar-action-btn" onClick={() => onEdit(saved)}>Open in Effects</button>}
          </div>
        </>
      )}
      {playback && <audio aria-label="Recorded take" controls src={playback} />}
      <StatusLine status={status} />
    </div>
  );
}
