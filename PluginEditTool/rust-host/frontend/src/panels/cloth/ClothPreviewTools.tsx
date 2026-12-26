import { useState } from 'react';
import { NumberField } from './ClothFields';
import { parseNumber } from './clothClient';
import type { ClothState } from './useCloth';

export default function ClothPreviewTools({ state, index }: { state: ClothState; index: number }) {
  const [text, setText] = useState({ frames: '120', sway: '0', swayHz: '1', windX: '0', windY: '0', windZ: '0' });
  const frames = parseNumber(text.frames);
  const sway = parseNumber(text.sway);
  const swayHz = parseNumber(text.swayHz);
  const windX = parseNumber(text.windX);
  const windY = parseNumber(text.windY);
  const windZ = parseNumber(text.windZ);
  const field = (label: string, key: keyof typeof text) => (
    <NumberField label={label} value={text[key]} onChange={value => setText(current => ({ ...current, [key]: value }))} />
  );
  const ready = frames !== null && sway !== null && swayHz !== null && windX !== null && windY !== null && windZ !== null;

  return (
    <section className="cloth-section" aria-label="Preview">
      <h4>Preview</h4>
      <span className="nif-flabel">Approximate: solves every constraint set and capsule. The game's solver differs.</span>
      <div className="cloth-grid">
        {field('Frames', 'frames')}
        {field('Sway distance', 'sway')}
        {field('Sway per second', 'swayHz')}
        {field('Wind X', 'windX')}
        {field('Wind Y', 'windY')}
        {field('Wind Z', 'windZ')}
      </div>
      <div className="cloth-row">
        <button className="sidebar-action-btn" disabled={state.busy || !ready}
                onClick={() => {
                  if (ready) void state.simulate({ cloth: state.clothIndex, frames, sway, swayHz, wind: [windX, windY, windZ] });
                }}>Simulate</button>
        <button className="sidebar-action-btn" disabled={!state.preview} onClick={state.stopPreview}>Stop</button>
        {state.preview ? <span className="nif-flabel">Frame {index + 1} of {state.preview.frames.length}</span> : null}
      </div>
    </section>
  );
}
