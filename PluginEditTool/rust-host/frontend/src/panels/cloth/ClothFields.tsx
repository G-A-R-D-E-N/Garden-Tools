import { useState } from 'react';
import { parseNumber } from './clothClient';

interface NumberProps {
  label: string;
  value: string;
  onChange: (value: string) => void;
}

export function NumberField({ label, value, onChange }: NumberProps) {
  return (
    <label className="cloth-field">{label}
      <input className="nif-in nif-num" type="number" step="any" value={value}
             onChange={event => onChange(event.target.value)} />
    </label>
  );
}

interface ApplyProps {
  label: string;
  action: string;
  initial?: number | null;
  disabled: boolean;
  onApply: (value: number) => void;
}

export function ApplyNumber({ label, action, initial, disabled, onApply }: ApplyProps) {
  const shown = initial === undefined || initial === null ? '' : String(initial);
  const [draft, setDraft] = useState({ from: shown, text: shown });
  if (draft.from !== shown) setDraft({ from: shown, text: shown });
  const text = draft.from === shown ? draft.text : shown;
  const setText = (next: string) => setDraft({ from: shown, text: next });
  const value = parseNumber(text);
  return (
    <div className="cloth-row">
      <NumberField label={label} value={text} onChange={setText} />
      <button className="sidebar-action-btn" disabled={disabled || value === null}
              onClick={() => { if (value !== null) onApply(value); }}>{action}</button>
    </div>
  );
}
