import DataFilePicker from '../../dataFiles/DataFilePicker';
import { AUDIO_FILTER, BITRATES, FUZ_FILTER, LIP_FILTER, OUT_FORMATS, WAV_FILTER, XWM_FILTER, type Mode } from './audioModel';
import type { AudioForm, Field } from './useAudioForm';
import type { AudioIo } from './useAudioSession';
import type { JSX } from 'react';

function DropPath({ io, field, placeholder }: { io: AudioIo; field: Field; placeholder: string }) {
  return (
    <div className={`audio-drop ${io.dragOver ? 'over' : ''}`}
         onDragOver={e => { e.preventDefault(); io.setDragOver(true); }}
         onDragLeave={() => io.setDragOver(false)}
         onDrop={e => io.onDrop(e, field)}>
      <input value={field.value} onChange={e => field.set(e.target.value)}
             placeholder={placeholder} />
    </div>
  );
}

interface FieldsProps { form: AudioForm; io: AudioIo }

function ToXwmFields({ form, io }: FieldsProps) {
  return (
    <>
      <label className="audio-field">
        <span>Source (audio or video file)</span>
        <DropPath io={io} field={form.xwmSource} placeholder="Path, or drag a file here…" />
        <div className="audio-input-row">
          <button className="sidebar-action-btn" onClick={() => io.browseFile(form.xwmSource, 'Select an audio or video file', AUDIO_FILTER)} disabled={io.unavailable}>File…</button>
        </div>
      </label>
      <label className="audio-field">
        <span>Output .xwm (default: alongside source)</span>
        <div className="audio-input-row">
          <input value={form.xwmOutput.value} onChange={e => form.xwmOutput.set(e.target.value)} placeholder="(default: same name, .xwm)" />
          <button className="sidebar-action-btn" onClick={() => io.browseSave(form.xwmOutput, 'Save xwm as', XWM_FILTER)} disabled={io.unavailable}>Save…</button>
        </div>
      </label>
      <label className="audio-field">
        <span>Bitrate</span>
        <select value={form.bitrate.value} onChange={e => form.bitrate.set(e.target.value)}>
          {BITRATES.map(b => <option key={b.value} value={b.value}>{b.label}</option>)}
        </select>
      </label>
    </>
  );
}

function FromXwmFields({ form, io }: FieldsProps) {
  return (
    <>
      <label className="audio-field">
        <span>Source .xwm</span>
        <DropPath io={io} field={form.decSource} placeholder="Path, or drag a .xwm file here…" />
        <div className="audio-input-row">
          <button className="sidebar-action-btn" onClick={() => io.browseFile(form.decSource, 'Select a .xwm file', XWM_FILTER)} disabled={io.unavailable}>File…</button>
        </div>
      </label>
      <DataFilePicker extensions={['.xwm']} kind="xWMA sound" disabled={io.unavailable} defaultOpen={!form.decSource.value} onError={message => io.appendLog('✗ ' + message)}
        onOpen={file => form.decSource.set(file.diskPath)} />
      <label className="audio-field">
        <span>Output format</span>
        <select value={form.decFormat.value} onChange={e => form.decFormat.set(e.target.value)}>
          {OUT_FORMATS.map(f => <option key={f} value={f}>{f}{f === 'wav' ? ' (no ffmpeg needed)' : ''}</option>)}
        </select>
      </label>
      <label className="audio-field">
        <span>Output file (default: alongside source)</span>
        <div className="audio-input-row">
          <input value={form.decOutput.value} onChange={e => form.decOutput.set(e.target.value)} placeholder={`(default: same name, .${form.decFormat.value})`} />
          <button className="sidebar-action-btn" onClick={() => io.browseSave(form.decOutput, 'Save as', 'All files|*.*')} disabled={io.unavailable}>Save…</button>
        </div>
      </label>
    </>
  );
}

function FuzMakeFields({ form, io }: FieldsProps) {
  return (
    <>
      <label className="audio-field">
        <span>Audio source (any format -- encoded to xwm first if needed)</span>
        <DropPath io={io} field={form.fuzAudioSource} placeholder="Path, or drag a file here…" />
        <div className="audio-input-row">
          <button className="sidebar-action-btn" onClick={() => io.browseFile(form.fuzAudioSource, 'Select an audio file', AUDIO_FILTER)} disabled={io.unavailable}>File…</button>
        </div>
      </label>
      <label className="audio-field">
        <span>Lip file (optional -- default: same name .lip next to the source)</span>
        <div className="audio-input-row">
          <input value={form.fuzLip.value} onChange={e => form.fuzLip.set(e.target.value)} placeholder="(auto-detected if present)" disabled={form.fuzNoLip.value} />
          <button className="sidebar-action-btn" onClick={() => io.browseFile(form.fuzLip, 'Select a .lip file', 'Lip file (*.lip)|*.lip|All files|*.*')} disabled={io.unavailable || form.fuzNoLip.value}>File…</button>
        </div>
      </label>
      <label className="audio-field">
        <span>Output .fuz</span>
        <div className="audio-input-row">
          <input value={form.fuzOutput.value} onChange={e => form.fuzOutput.set(e.target.value)} placeholder="Required" />
          <button className="sidebar-action-btn" onClick={() => io.browseSave(form.fuzOutput, 'Save fuz as', FUZ_FILTER)} disabled={io.unavailable}>Save…</button>
        </div>
      </label>
      <div className="audio-opts">
        <label><input type="checkbox" checked={form.fuzNoLip.value} onChange={e => form.fuzNoLip.set(e.target.checked)} /> No lip (voice-only fuz)</label>
      </div>
    </>
  );
}

function FuzExtractFields({ form, io }: FieldsProps) {
  return (
    <>
      <label className="audio-field">
        <span>Source .fuz</span>
        <DropPath io={io} field={form.extSource} placeholder="Path, or drag a .fuz file here…" />
        <div className="audio-input-row">
          <button className="sidebar-action-btn" onClick={() => io.browseFile(form.extSource, 'Select a .fuz file', FUZ_FILTER)} disabled={io.unavailable}>File…</button>
        </div>
      </label>
      <DataFilePicker extensions={['.fuz']} kind="voice file" disabled={io.unavailable} defaultOpen={!form.extSource.value} onError={message => io.appendLog('✗ ' + message)}
        onOpen={file => form.extSource.set(file.diskPath)} />
      <label className="audio-field">
        <span>xwm output (default: alongside source)</span>
        <input value={form.extXwmOut.value} onChange={e => form.extXwmOut.set(e.target.value)} placeholder="(default: same name, .xwm)" />
      </label>
      <label className="audio-field">
        <span>lip output (default: alongside source)</span>
        <input value={form.extLipOut.value} onChange={e => form.extLipOut.set(e.target.value)} placeholder="(default: same name, .lip)" />
      </label>
      <div className="audio-opts">
        <label><input type="checkbox" checked={form.extAlsoWav.value} onChange={e => form.extAlsoWav.set(e.target.checked)} /> Also decode to .wav</label>
      </div>
    </>
  );
}

function LipFields({ form, io }: FieldsProps) {
  return (
    <>
      <label className="audio-field">
        <span>Voice line (PCM .wav, or leave empty to time from text)</span>
        <DropPath io={io} field={form.lipSource} placeholder="Path, or drag a .wav file here…" />
        <div className="audio-input-row">
          <button className="sidebar-action-btn" onClick={() => io.browseFile(form.lipSource, 'Select a .wav voice line', WAV_FILTER)} disabled={io.unavailable}>File…</button>
        </div>
      </label>
      <label className="audio-field">
        <span>Dialogue text (English)</span>
        <textarea value={form.lipText.value} rows={4} onChange={e => form.lipText.set(e.target.value)}
                  placeholder="What the voice line says" />
      </label>
      {!form.lipSource.value.trim() && (
        <label className="audio-field">
          <span>Line length in seconds (needed without a .wav)</span>
          <input type="number" min={0} step="any" value={form.lipSeconds.value} onChange={e => form.lipSeconds.set(e.target.value)} />
        </label>
      )}
      <label className="audio-field">
        <span>Output .lip (default: alongside the wav; required without one)</span>
        <div className="audio-input-row">
          <input value={form.lipOutput.value} onChange={e => form.lipOutput.set(e.target.value)} placeholder="(default: same name, .lip)" />
          <button className="sidebar-action-btn" onClick={() => io.browseSave(form.lipOutput, 'Save lip as', LIP_FILTER)} disabled={io.unavailable}>Save…</button>
        </div>
      </label>
    </>
  );
}

const MODE_FIELDS: Record<Mode, (props: FieldsProps) => JSX.Element> = {
  'to-xwm': ToXwmFields,
  'from-xwm': FromXwmFields,
  'fuz-make': FuzMakeFields,
  'fuz-extract': FuzExtractFields,
  'lip-generate': LipFields,
};

export default function ModeFields({ mode, form, io }: FieldsProps & { mode: Mode }) {
  const Fields = MODE_FIELDS[mode];
  return <Fields form={form} io={io} />;
}
