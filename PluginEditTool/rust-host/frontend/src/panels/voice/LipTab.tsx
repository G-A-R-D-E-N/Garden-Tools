import { useState } from 'react';
import type { VoiceHost } from '../../core/hosts/voice';
import { useStored, useTask } from './voiceHooks';
import { OverwriteBox, PathField, StatusLine, WAV_OUT_FILTER } from './voiceShared';

const LIP_FILTER = 'Lip files (*.lip)|*.lip';

export default function LipTab({ voice, text, setText }: { voice: VoiceHost; text: string; setText: (next: string) => void }) {
  const [source, setSource] = useStored('lipSource', '');
  const [output, setOutput] = useStored('lipOutput', '');
  const [sex, setSex] = useStored('lipVoice', 'male');
  const [overwrite, setOverwrite] = useState(false);
  const { busy, status, run } = useTask();

  const generate = () => run(async () => {
    const reply = await voice.GestureLip(source.trim(), text.trim(), output.trim(), sex === 'female', overwrite);
    return `Saved ${reply.outputPath} (${reply.frameCount} frames)`;
  });

  return (
    <div className="voice-single">
      <span className="voice-muted">
        Lip sync with brow and eye movement, written in the facial-control LIP format. It needs the game's
        Misc\FaceEmotions.bin in the loaded Data folder.
      </span>
      <PathField label="Spoken WAV" value={source} onChange={setSource}
                 browse={{ kind: 'file', title: 'Select the spoken line', filter: WAV_OUT_FILTER }} />
      <label className="audio-field">
        <span>Dialogue text</span>
        <input value={text} onChange={e => setText(e.target.value)} />
      </label>
      <label className="audio-field">
        <span>Voice</span>
        <select value={sex} onChange={e => setSex(e.target.value)}>
          <option value="male">Male</option>
          <option value="female">Female</option>
        </select>
      </label>
      <PathField label="Output .lip" value={output} onChange={setOutput}
                 browse={{ kind: 'save', title: 'Save lip file as', filter: LIP_FILTER }} />
      <OverwriteBox checked={overwrite} onChange={setOverwrite} />
      <div className="voice-actions">
        <button type="button" className="audio-run" disabled={busy || !source.trim() || !text.trim() || !output.trim()}
                onClick={generate}>Generate lip with gestures</button>
      </div>
      <StatusLine status={status} />
    </div>
  );
}
