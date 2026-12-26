import { useId } from 'react';
import type { HkxGripRow, HkxLimb } from './hkxRetargetClient';

interface Props {
  feet: HkxLimb[];
  grips: HkxGripRow[];
  bones: string[];
  disabled: boolean;
  onFeet: (feet: HkxLimb[]) => void;
  onGrips: (grips: HkxGripRow[]) => void;
}

const PARTS = ['root', 'middle', 'end'] as const;
const GRIP_PARTS = [...PARTS, 'anchor'] as const;
const DISTANCES = [['holdWithin', 'hold within'], ['releaseBeyond', 'release beyond']] as const;
const EMPTY_FOOT: HkxLimb = { root: '', middle: '', end: '' };
const EMPTY_GRIP: HkxGripRow = { ...EMPTY_FOOT, anchor: '', holdWithin: '', releaseBeyond: '' };

export default function HkxRetargetLimbs({ feet, grips, bones, disabled, onFeet, onGrips }: Props) {
  const list = useId();
  const cell = (label: string, value: string, set: (next: string) => void, bone: boolean) => (
    <input key={label} value={value} disabled={disabled} aria-label={label} placeholder={label}
           list={bone ? list : undefined} onChange={e => set(e.target.value)} />
  );
  const setFoot = (at: number, change: Partial<HkxLimb>) =>
    onFeet(feet.map((foot, i) => (i === at ? { ...foot, ...change } : foot)));
  const setGrip = (at: number, change: Partial<HkxGripRow>) =>
    onGrips(grips.map((grip, i) => (i === at ? { ...grip, ...change } : grip)));

  return (
    <>
      <datalist id={list}>{bones.map((bone, at) => <option key={`${at}:${bone}`} value={bone} />)}</datalist>
      {feet.map((foot, at) => (
        <div className="hkx-field" key={at}>
          <span className="hkx-field-label">Pinned foot {at + 1} (target bones)</span>
          <div className="hkx-field-row">
            {PARTS.map(part => cell(`Foot ${at + 1} ${part} bone`, foot[part], next => setFoot(at, { [part]: next }), true))}
            <button className="sidebar-action-btn" disabled={disabled}
                    onClick={() => onFeet(feet.filter((_, i) => i !== at))}>Remove foot {at + 1}</button>
          </div>
        </div>
      ))}
      {grips.map((grip, at) => (
        <div className="hkx-field" key={at}>
          <span className="hkx-field-label">Gripping hand {at + 1} (target bones; distances are optional)</span>
          <div className="hkx-field-row">
            {GRIP_PARTS.map(part => cell(`Hand ${at + 1} ${part} bone`, grip[part], next => setGrip(at, { [part]: next }), true))}
            {DISTANCES.map(([key, label]) => cell(`Hand ${at + 1} ${label}`, grip[key], next => setGrip(at, { [key]: next }), false))}
            <button className="sidebar-action-btn" disabled={disabled}
                    onClick={() => onGrips(grips.filter((_, i) => i !== at))}>Remove hand {at + 1}</button>
          </div>
        </div>
      ))}
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={disabled} onClick={() => onFeet([...feet, EMPTY_FOOT])}>
          Add pinned foot
        </button>
        <button className="sidebar-action-btn" disabled={disabled} onClick={() => onGrips([...grips, EMPTY_GRIP])}>
          Add gripping hand
        </button>
      </div>
    </>
  );
}
