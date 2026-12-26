import { useState } from 'react';
import { PART_COLOURS, PART_KINDS, type Part, type PartKind, type Vec3 } from './vehicleModel';
import type { SliceForm, VehiclePanelModel } from './useVehiclePanel';

const SPINS: PartKind[] = ['boat_screw', 'propeller', 'rotor'];
const HINGES: PartKind[] = ['flap', 'aileron', 'elevator', 'rudder'];
const BOXED: PartKind[] = ['track_link', 'brake_lens'];

const point = (value: Vec3) => value.map(n => n.toFixed(2)).join(', ');
const colour = (index: number) => `rgb(${PART_COLOURS[index % PART_COLOURS.length].map(c => Math.round(c * 255)).join(',')})`;

export function OptionalNumber({ label, value, placeholder, onChange }: {
  label: string;
  value: number | undefined;
  placeholder?: string;
  onChange: (value: number | undefined) => void;
}) {
  return (
    <label className="papyrus-field">
      <span>{label}</span>
      <input type="number" step="any" value={value ?? ''} placeholder={placeholder}
        onChange={e => onChange(e.target.value === '' ? undefined : Number(e.target.value))} />
    </label>
  );
}

function fitted(part: Part | undefined): string[] {
  if (!part) return [];
  const points = ([['Pivot', part.pivot], ['Axis', part.axis], ['Muzzle', part.muzzle],
    ['Left hand', part.left_hand], ['Right hand', part.right_hand]] as const)
    .flatMap(([label, value]) => value ? [`${label} ${point(value)}`] : []);
  const sizes = ([['Radius', part.radius], ['Width', part.width], ['Grip radius', part.grip_radius]] as const)
    .flatMap(([label, value]) => value === undefined ? [] : [`${label} ${value.toFixed(2)}`]);
  return [...points, ...sizes];
}

function regionText(part: Part) {
  switch (part.region?.kind) {
    case 'wheel': return 'Fused wheel';
    case 'slice': return 'Slice';
    case 'box':
    case 'rear_glass': return 'Box';
    default:
      if (part.selection?.middles.length) return `${part.selection.middles.length} picked triangles`;
      return part.kind === 'lens' ? 'Around the lamps' : 'Nothing yet';
  }
}

function SliceControls({ p, index }: { p: VehiclePanelModel; index: number }) {
  const [form, setForm] = useState<SliceForm>({ axis: 2, keepAbove: true, offset: 0, limitToSelection: false });
  return (
    <div className="vehicle-slice">
      <label className="papyrus-field">
        <span>Slice axis</span>
        <select value={form.axis} onChange={e => setForm({ ...form, axis: Number(e.target.value) as SliceForm['axis'] })}>
          <option value={0}>X (right)</option>
          <option value={1}>Y (nose)</option>
          <option value={2}>Z (up)</option>
        </select>
      </label>
      <label className="papyrus-field">
        <span>Take the side</span>
        <select value={form.keepAbove ? 'above' : 'below'} onChange={e => setForm({ ...form, keepAbove: e.target.value === 'above' })}>
          <option value="above">Above the cut</option>
          <option value="below">Below the cut</option>
        </select>
      </label>
      <OptionalNumber label="Cut at" value={form.offset} onChange={offset => setForm({ ...form, offset: offset ?? 0 })} />
      <label><input type="checkbox" checked={form.limitToSelection}
        onChange={e => setForm({ ...form, limitToSelection: e.target.checked })} /> Only inside the selection&apos;s box</label>
      <button className="sidebar-action-btn" onClick={() => void p.slicePart(index, form)}
        disabled={p.busy || (form.limitToSelection && !p.selection.middles.length)}>Slice into this part</button>
    </div>
  );
}

function PartSettings({ p, index }: { p: VehiclePanelModel; index: number }) {
  const part = p.project.parts[index];
  const preview = p.cut?.project?.parts[index];
  const picked = p.selection.middles.length > 0;
  const set = (patch: Partial<Part>) => p.patchPart(index, patch);
  return (
    <div className="vehicle-part-settings">
      <label className="papyrus-field">
        <span>Node name</span>
        <input type="text" value={part.name} placeholder={preview?.name} onChange={e => set({ name: e.target.value })} />
      </label>
      <label className="papyrus-field">
        <span>Kind</span>
        <select value={part.kind} onChange={e => set({ kind: e.target.value as PartKind })}>
          {PART_KINDS.map(kind => <option key={kind} value={kind}>{kind.replace(/_/g, ' ')}</option>)}
        </select>
      </label>
      <label className="papyrus-field">
        <span>Parent part</span>
        <select value={part.parent ?? ''} onChange={e => set({ parent: e.target.value || undefined })}>
          <option value="">None</option>
          {p.cut?.project?.parts.map((other, i) => i === index ? null : <option key={other.name} value={other.name}>{other.name}</option>)}
        </select>
      </label>
      {(part.kind === 'wheel' || part.kind === 'hidden_wheel') && (
        <>
          <OptionalNumber label="Radius" value={part.radius} placeholder={preview?.radius?.toFixed(2)} onChange={radius => set({ radius })} />
          <OptionalNumber label="Width" value={part.width} placeholder={preview?.width?.toFixed(2)} onChange={width => set({ width })} />
        </>
      )}
      {HINGES.includes(part.kind) && <OptionalNumber label="Degrees of travel" value={part.deg} onChange={deg => set({ deg })} />}
      {(HINGES.includes(part.kind) || SPINS.includes(part.kind)) && (
        <label><input type="checkbox" checked={!!part.flip}
          onChange={e => set({ flip: e.target.checked, axis: undefined })} /> Flip the axis</label>
      )}
      {part.kind === 'track_link' && (
        <label><input type="checkbox" checked={!!part.hinged} onChange={e => set({ hinged: e.target.checked })} /> Hinged links</label>
      )}
      <div className="vehicle-row">
        <button className="sidebar-action-btn" onClick={() => p.assignSelection(index)} disabled={!picked}>Use selection</button>
        <button className="sidebar-action-btn" onClick={() => p.showPart(index)} disabled={p.busy}>Select its triangles</button>
        {part.kind === 'wheel' && (
          <button className="sidebar-action-btn" onClick={() => void p.fuseWheel(index)} disabled={p.busy || !picked}
            title="Cut a wheel that is welded to the body">Cut fused wheel</button>
        )}
        {BOXED.includes(part.kind) && (
          <button className="sidebar-action-btn" onClick={() => void p.boxPart(index)} disabled={p.busy || !picked}>Box from selection</button>
        )}
        <button className="sidebar-action-btn" onClick={() => set({ pivot: undefined, axis: undefined, muzzle: undefined,
          left_hand: undefined, right_hand: undefined, radius: undefined, width: undefined, grip_radius: undefined })}>Fit again</button>
      </div>
      <SliceControls p={p} index={index} />
      <ul className="vehicle-fitted">{fitted(preview).map(line => <li key={line}>{line}</li>)}</ul>
    </div>
  );
}

export default function VehicleParts({ p }: { p: VehiclePanelModel }) {
  const { parts, deleted } = p.project;
  return (
    <section>
      <h4>Parts</h4>
      <button className="sidebar-action-btn" onClick={p.addPart} disabled={!p.project.source}>Add part</button>
      <ul className="vehicle-parts">
        {parts.map((part, index) => (
          <li key={index} className={index === p.partIndex ? 'active' : ''}>
            <button className="vehicle-part" onClick={() => p.setPartIndex(index)}>
              <span className="vehicle-swatch" style={{ background: colour(index) }} />
              {part.name || p.cut?.project?.parts[index]?.name || `Part ${index + 1}`}
              <small>{part.kind.replace(/_/g, ' ')} · {regionText(part)} · {p.cut?.parts[index]?.triangles ?? 0} tris</small>
            </button>
            <button title="Claim triangles earlier" onClick={() => p.movePart(index, -1)} disabled={p.busy || index === 0}>↑</button>
            <button title="Claim triangles later" onClick={() => p.movePart(index, 1)} disabled={p.busy || index === parts.length - 1}>↓</button>
            <button title="Remove part" onClick={() => p.removePart(index)} disabled={p.busy}>✕</button>
          </li>
        ))}
      </ul>
      {p.partIndex >= 0 && p.partIndex < parts.length && <PartSettings key={p.partIndex} p={p} index={p.partIndex} />}
      <div className="vehicle-row">
        <button className="sidebar-action-btn" onClick={() => void p.deleteSelection()} disabled={p.busy || !p.selection.middles.length}>
          Delete selection
        </button>
        <button className="sidebar-action-btn" onClick={() => p.setProject(current => ({ ...current, deleted: [] }))}
          disabled={!deleted.length}>Restore deleted ({deleted.length})</button>
      </div>
    </section>
  );
}
