import { useId } from 'react';
import type { DetectedLocation } from '../core/backend';
import { resolveLocation } from './locationState';

const PILL_TEXT = { auto: 'Auto-detected', custom: 'Custom', missing: 'Not found' } as const;

interface PathFieldProps {
  label: string;
  hint?: string;
  value: string;
  placeholder?: string;
  location?: DetectedLocation;
  onChange: (value: string) => void;
  onBrowse?: () => void;
}

export default function PathField({ label, hint, value, placeholder, location, onChange, onBrowse }: PathFieldProps) {
  const id = useId();
  const state = resolveLocation(location, value);
  const canReset = !!state && !!value.trim() && !!state.autoPath && value.trim() !== state.autoPath;
  return (
    <div className="settings-field">
      <div className="settings-field-head">
        <label htmlFor={id}>{label}</label>
        {state && <span className={`settings-pill ${state.kind}`}>{PILL_TEXT[state.kind]}</span>}
      </div>
      <div className="settings-input-row">
        <input id={id} value={value} onChange={e => onChange(e.target.value)}
          placeholder={state?.autoPath || (location?.source === 'bundled' ? location.effective : placeholder)} />
        {canReset && <button className="settings-btn subtle" onClick={() => onChange('')}>Use Auto</button>}
        {onBrowse && <button className="settings-btn" onClick={onBrowse}>Browse</button>}
      </div>
      {hint && <span className="settings-hint">{hint}</span>}
    </div>
  );
}
