import { Music, X, FileAudio2, Waves, Combine, Split, Mic, Play } from 'lucide-react';
import { getAudio } from '../../core/backend';
import './AudioPanel.css';
import ModeFields from './AudioFields';
import { JOBS, modeLabel, type Mode } from './audioModel';
import AudioOutput from './AudioOutput';
import { useAudioForm } from './useAudioForm';
import { useAudioIo, useAudioLog, useAudioRun } from './useAudioSession';

const MODE_TABS: { mode: Mode; label: string; Icon: typeof Music }[] = [
  { mode: 'to-xwm', label: 'To XWM', Icon: FileAudio2 },
  { mode: 'from-xwm', label: 'From XWM', Icon: Waves },
  { mode: 'fuz-make', label: 'Make Fuz', Icon: Combine },
  { mode: 'fuz-extract', label: 'Extract Fuz', Icon: Split },
  { mode: 'lip-generate', label: 'Generate LIP', Icon: Mic },
];

export default function AudioPanel({ onClose }: { onClose: () => void }) {
  const audio = getAudio();
  const form = useAudioForm();
  const { log, append, clear } = useAudioLog();
  const { mode, busy, result, lastOutDir, switchMode, run, openOut } = useAudioRun(audio, append);
  const io = useAudioIo(audio, append);
  const job = audio ? JOBS[mode](audio, form) : null;

  return (
    <div className="audio-overlay" onClick={onClose}>
      <div className="audio-modal glass-panel" onClick={e => e.stopPropagation()}>
        <div className="audio-header">
          <span className="audio-title"><Music size={16} /> Audio</span>
          <div className="audio-modes">
            {MODE_TABS.map(({ mode: id, label, Icon }) => (
              <button key={id} className={`audio-mode ${mode === id ? 'active' : ''}`} onClick={() => switchMode(id)}><Icon size={14} /> {label}</button>
            ))}
          </div>
          <button className="audio-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {!audio && <div className="audio-warn">Audio bridge not available -- run the desktop app (not the browser dev server).</div>}

        <div className="audio-body">
          <div className="audio-form">
            <ModeFields mode={mode} form={form} io={io} />

            <button className="audio-run" onClick={() => run(job)} disabled={busy || !job}>
              <Play size={14} /> {busy ? 'Working…' : modeLabel(mode)}
            </button>
          </div>

          <AudioOutput result={result} lastOutDir={lastOutDir} log={log} onOpenFolder={openOut} onClear={clear} />
        </div>
      </div>
    </div>
  );
}
