import { Trash2 } from 'lucide-react';
import type { NifConnectPoint } from '../../core/backend';
import { replaceAt } from '../fomod/fomodModel';

function NumberField({ value, onChange, disabled }: { value: number; onChange: (value: number) => void; disabled: boolean }) {
  return (
    <input type="number" step="any" disabled={disabled} value={Number.isFinite(value) ? value : ''}
           onChange={e => onChange(e.target.value === '' ? NaN : Number(e.target.value))} />
  );
}

export default function PointRow({ point, index, disabled, onChange, onRemove, onFocus }: {
  point: NifConnectPoint;
  index: number;
  disabled: boolean;
  onChange: (patch: Partial<NifConnectPoint>) => void;
  onRemove: () => void;
  onFocus: () => void;
}) {
  return (
    <div className="nif-cp-point" onFocus={onFocus}>
      <div className="nif-cp-row">
        <label>Parent <input value={point.parent} disabled={disabled} placeholder="empty or WorkshopConnectPoints"
                             onChange={e => onChange({ parent: e.target.value })} /></label>
        <label>Name <input value={point.name} disabled={disabled} onChange={e => onChange({ name: e.target.value })} /></label>
        <button className="sidebar-action-btn" aria-label={`Remove point ${index + 1}`} disabled={disabled} onClick={onRemove}>
          <Trash2 size={12} />
        </button>
      </div>
      <div className="nif-cp-row">
        <span>Rotation w x y z</span>
        {point.rotation.map((v, k) => (
          <NumberField key={k} value={v} disabled={disabled} onChange={x => onChange({ rotation: replaceAt(point.rotation, k, x) })} />
        ))}
        {point.rotation.every(v => v === 0) && <span>connect point rotation must not be zero</span>}
      </div>
      <div className="nif-cp-row">
        <span>Translation x y z</span>
        {point.translation.map((v, k) => (
          <NumberField key={k} value={v} disabled={disabled} onChange={x => onChange({ translation: replaceAt(point.translation, k, x) })} />
        ))}
        <span>Scale</span>
        <NumberField value={point.scale} disabled={disabled} onChange={x => onChange({ scale: x })} />
      </div>
    </div>
  );
}
