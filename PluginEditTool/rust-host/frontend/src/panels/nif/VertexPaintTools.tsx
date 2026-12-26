import { useState } from 'react';
import { numOf } from '../../util/numInput';
import { fromHex, toHex } from '../../util/colorHex';
import type { Axis, Channel, Paint } from './useVertexShapes';

function ColourField({ label, value, onChange }: { label: string; value: number[]; onChange: (next: number[]) => void }) {
  return (
    <span className="nif-vc-colour">
      <span className="nif-vc-swatch" style={{ background: `rgba(${value.slice(0, 3).map(c => Math.round(c * 255)).join(', ')}, ${value[3]})` }} />
      <input type="color" aria-label={label} value={toHex(value)} onChange={e => onChange([...fromHex(e.target.value), value[3]])} />
      <input className="nif-in nif-uv-num" type="number" min={0} max={1} step="any" aria-label={`${label} alpha`}
        value={value[3]} onChange={e => onChange([...value.slice(0, 3), numOf(e)])} />
    </span>
  );
}

export default function VertexPaintTools({ locked, hasColours, selectedHere, selection, onPaint }: {
  locked: boolean;
  hasColours: boolean;
  selectedHere: boolean;
  selection: { verts: readonly number[] } | null;
  onPaint: (label: string, op: Paint) => void;
}) {
  const [color, setColor] = useState<number[]>([1, 1, 1, 1]);
  const [endColor, setEndColor] = useState<number[]>([0, 0, 0, 1]);
  const [channel, setChannel] = useState<Channel>('red');
  const [value, setValue] = useState(1);
  const [axis, setAxis] = useState<Axis>('x');
  const paintLocked = locked || !hasColours;

  return (
    <>
      <div className="nif-uv-toolbar">
        <ColourField label="Colour" value={color} onChange={setColor} />
        <button className="sidebar-action-btn" disabled={paintLocked} title="Paint every vertex with Colour"
          onClick={() => onPaint('filled all vertices', { kind: 'fill', color })}>Fill all</button>
        <button className="sidebar-action-btn" disabled={paintLocked || !selectedHere}
          title="Paint the vertices selected in the viewport or UV editor with Colour"
          onClick={() => onPaint('filled selected vertices', { kind: 'fill', color, vertices: [...(selection?.verts ?? [])] })}>Fill selected</button>
      </div>
      <div className="nif-uv-toolbar">
        <label className="nif-uv-field">Channel
          <select aria-label="Channel" value={channel} onChange={e => setChannel(e.target.value as Channel)}>
            <option value="red">Red</option>
            <option value="green">Green</option>
            <option value="blue">Blue</option>
            <option value="alpha">Alpha</option>
          </select>
        </label>
        <input className="nif-in nif-uv-num" type="number" min={0} max={1} step="any" aria-label="Channel value"
          value={value} onChange={e => setValue(numOf(e))} />
        <button className="sidebar-action-btn" disabled={paintLocked} title="Set one channel on every vertex"
          onClick={() => onPaint(`set ${channel} on every vertex`, { kind: 'channel', channel, value })}>Set channel</button>
      </div>
      <div className="nif-uv-toolbar">
        <label className="nif-uv-field">Gradient
          <select aria-label="Gradient axis" value={axis} onChange={e => setAxis(e.target.value as Axis)}>
            <option value="x">X</option>
            <option value="y">Y</option>
            <option value="z">Z</option>
          </select>
        </label>
        <ColourField label="End colour" value={endColor} onChange={setEndColor} />
        <button className="sidebar-action-btn" disabled={paintLocked}
          title="Ramp from Colour to End colour along the axis, across the whole shape"
          onClick={() => onPaint(`gradient along ${axis}`, { kind: 'gradient', axis, color, endColor })}>Gradient</button>
      </div>
      <div className="nif-uv-toolbar">
        <button className="sidebar-action-btn" disabled={locked || hasColours}
          title="Add white vertex colours to a shape that has none"
          onClick={() => onPaint('enabled colours', { kind: 'enable' })}>Enable colours</button>
      </div>
    </>
  );
}
