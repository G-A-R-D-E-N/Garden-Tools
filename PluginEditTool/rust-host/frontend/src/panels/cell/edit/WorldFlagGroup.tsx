import { useState } from 'react';
import type { WorldPropertyChanges } from '../../../core/backend';
import { toggleWorldFlag, type WorldFlag } from './worldspaceFlags';

export default function WorldFlagGroup({ name, label, bits, value, readOnly, onEdit }: {
  name: string;
  label: string;
  bits: WorldFlag[];
  value: number | null;
  readOnly?: boolean;
  onEdit: (changes: WorldPropertyChanges) => Promise<string | null>;
}) {
  const [error, setError] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);

  const toggle = async (bit: number, on: boolean) => {
    if (busy) return;
    setBusy(true);
    try {
      const failure = await onEdit({ [name]: toggleWorldFlag(value, bit, on) });
      setError(failure);
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err));
    } finally {
      setBusy(false);
    }
  };

  return (
    <fieldset className="cell-flags world-flags" disabled={busy || readOnly}>
      <legend>{label}</legend>
      {bits.map(flag => (
        <label key={flag.bit} className="cell-flag">
          <input
            type="checkbox"
            checked={((value ?? 0) & flag.bit) !== 0}
            onChange={e => void toggle(flag.bit, e.currentTarget.checked)}
          />
          <span>{flag.label}</span>
        </label>
      ))}
      {error && <div className="papyrus-warn">{error}</div>}
    </fieldset>
  );
}
