import type { CellPlacedReference } from '../../../core/backend';
import { transformAt, type TransformForm } from './authoredRequest';

const FIELDS: [keyof TransformForm, string][] = [['x', 'X'], ['y', 'Y'], ['z', 'Z'], ['rx', 'Rot X'], ['ry', 'Rot Y'], ['rz', 'Rot Z']];

export default function TransformFields(
  { value, onChange, selected }: { value: TransformForm; onChange: (next: TransformForm) => void; selected: CellPlacedReference | null }
) {
  return (
    <div className="cell-tools-row">
      {FIELDS.map(([key, label]) => (
        <label key={key}>{label} <input className="cell-tools-number" aria-label={label} value={value[key]}
          onChange={e => onChange({ ...value, [key]: e.target.value })} /></label>
      ))}
      <button className="papyrus-copy" disabled={!selected} onClick={() => onChange(transformAt(selected?.position))}>Use selected position</button>
      <span className="cell-tools-note">rotation in degrees</span>
    </div>
  );
}
