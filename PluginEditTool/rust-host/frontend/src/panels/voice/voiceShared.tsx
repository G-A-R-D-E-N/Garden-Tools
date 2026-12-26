import { useState } from 'react';
import { getAudio } from '../../core/backend';
import { bridgeErrorText } from '../../core/errors';
import type { Status } from './voiceHooks';

export const WAV_OUT_FILTER = 'Wave audio (*.wav)|*.wav|All files|*.*';
export const SOUND_FILTER = 'Sound (*.wav;*.xwm;*.fuz)|*.wav;*.xwm;*.fuz|All files|*.*';
export const PRESET_FILTER = 'Effect preset (*.json)|*.json|All files|*.*';

export function StatusLine({ status }: { status: Status | null }) {
  if (!status) return null;
  return <div className={`voice-status ${status.ok ? 'ok' : 'error'}`} role="status">{status.text}</div>;
}

type Browse = { kind: 'file' | 'save'; title: string; filter: string } | { kind: 'folder'; title: string };

const BROWSE_LABEL = { file: 'File…', save: 'Save…', folder: 'Folder…' } as const;

async function pick(browse: Browse): Promise<string> {
  const audio = getAudio();
  if (!audio) return '';
  if (browse.kind === 'folder') return audio.BrowseForFolder(browse.title);
  return browse.kind === 'file'
    ? audio.BrowseForFile(browse.title, browse.filter)
    : audio.BrowseForSave(browse.title, browse.filter);
}

export function PathField({ label, value, onChange, browse, placeholder }: {
  label: string;
  value: string;
  onChange: (next: string) => void;
  browse: Browse;
  placeholder?: string;
}) {
  const [browseError, setBrowseError] = useState('');
  return (
    <div className="audio-field">
      <span>{label}</span>
      <div className="audio-input-row">
        <input aria-label={label} value={value} placeholder={placeholder} onChange={e => { setBrowseError(''); onChange(e.target.value); }} />
        <button type="button" className="sidebar-action-btn" onClick={() => {
          setBrowseError('');
          void pick(browse).then(
            p => { if (p) onChange(p); },
            err => setBrowseError(bridgeErrorText(err)),
          );
        }}>
          {BROWSE_LABEL[browse.kind]}
        </button>
      </div>
      {browseError && <div className="voice-status error" role="alert">{browseError}</div>}
    </div>
  );
}

export function OverwriteBox({ checked, onChange }: { checked: boolean; onChange: (next: boolean) => void }) {
  return (
    <div className="audio-opts">
      <label><input type="checkbox" checked={checked} onChange={e => onChange(e.target.checked)} /> Overwrite existing files</label>
    </div>
  );
}
