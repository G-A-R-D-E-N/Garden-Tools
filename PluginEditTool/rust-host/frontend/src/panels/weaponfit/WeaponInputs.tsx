import { useState } from 'react';
import { FolderOpen } from 'lucide-react';
import type { WeaponSession } from './useWeaponFit';
import { ZERO_OFFSET, type Offset, type WeaponPaths, type WeaponTab } from './weaponModel';

const NIF_FILTER = 'NIF mesh (*.nif)|*.nif|All files|*.*';
const HKX_FILTER = 'Havok file (*.hkx)|*.hkx|All files|*.*';

function fields(tab: WeaponTab): [keyof WeaponPaths, string, string][] {
  return [
    ['weapon', tab === 'scope' ? 'Weapon NIF' : 'Vanilla reference weapon NIF', NIF_FILTER],
    ['attachment', tab === 'scope' ? 'Scope or sight NIF' : 'New weapon NIF', NIF_FILTER],
    ['skeleton', 'First person skeleton HKX (optional)', HKX_FILTER],
    ['animation', tab === 'scope' ? 'Sighted (ADS) animation HKX (optional)' : 'Weapon animation HKX (optional)', HKX_FILTER],
    ['baseClip', 'Base pose HKX for an additive animation (optional)', HKX_FILTER],
    ['body', 'Arms or body NIF (optional)', NIF_FILTER],
  ];
}

export function WeaponPathFields({ session }: { session: WeaponSession }) {
  const { tab, paths, setPath, browse, load, unavailable, busy } = session;
  return (
    <>
      {fields(tab).map(([key, label, filter]) => (
        <label className="papyrus-field" key={key}>
          <span>{label}</span>
          <div className="papyrus-input-row">
            <input value={paths[key]} aria-label={label} onChange={e => setPath(key, e.target.value)} />
            <button type="button" className="nif-mini-btn" title={`Browse for ${label}`} disabled={unavailable}
                    onClick={() => browse(key, label, filter)}>
              <FolderOpen size={14} />
            </button>
          </div>
        </label>
      ))}
      <button className="sidebar-action-btn" onClick={load}
              disabled={unavailable || !!busy || !paths.weapon.trim() || !paths.attachment.trim()}>
        Load preview
      </button>
    </>
  );
}

function NumberField({ label, value, min, max, step, accept, onChange }: {
  label: string;
  value: number;
  min: number;
  max: number;
  step: number;
  accept: (next: number) => boolean;
  onChange: (next: number) => void;
}) {
  const [draft, setDraft] = useState<string | null>(null);
  const take = (raw: string) => {
    const next = Number(raw);
    if (raw.trim() && Number.isFinite(next) && accept(next)) onChange(next);
  };
  return (
    <div className="weapon-number">
      <span>{label}</span>
      <input type="range" min={min} max={max} step={step} value={value} aria-label={`${label} slider`}
             onChange={e => { setDraft(null); take(e.target.value); }} />
      <input type="number" className="nif-in" step={step} aria-label={label}
             value={draft ?? String(Math.round(value * 10000) / 10000)}
             onChange={e => { setDraft(e.target.value); take(e.target.value); }}
             onBlur={() => setDraft(null)} />
    </div>
  );
}

const AXES = ['X', 'Y', 'Z'] as const;
const ROTATIONS = ['Pitch (X)', 'Roll (Y)', 'Yaw (Z)'] as const;

export function WeaponOffsetFields({ offset, onChange }: { offset: Offset; onChange: (next: Offset) => void }) {
  const axis = (key: 'translation' | 'rotation', index: number, next: number) => {
    const values: Offset['translation'] = [...offset[key]];
    values[index] = next;
    onChange({ ...offset, [key]: values });
  };
  return (
    <fieldset className="weapon-group">
      <legend>Offset</legend>
      {AXES.map((label, i) => (
        <NumberField key={label} label={label} value={offset.translation[i]} min={-50} max={50} step={0.05}
                     accept={() => true} onChange={next => axis('translation', i, next)} />
      ))}
      {ROTATIONS.map((label, i) => (
        <NumberField key={label} label={label} value={offset.rotation[i]} min={-180} max={180} step={0.5}
                     accept={() => true} onChange={next => axis('rotation', i, next)} />
      ))}
      <NumberField label="Scale" value={offset.scale} min={0.1} max={3} step={0.01}
                   accept={next => next > 0} onChange={scale => onChange({ ...offset, scale })} />
      <button type="button" className="sidebar-action-btn" onClick={() => onChange(ZERO_OFFSET)}>Reset offset</button>
    </fieldset>
  );
}
