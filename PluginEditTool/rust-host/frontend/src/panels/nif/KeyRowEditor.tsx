import type { KeyRow } from './keyToolsClient';

export default function KeyRowEditor({ row, at, labels, idle, removable, onCell, onRemove }: {
  row: KeyRow;
  at: number;
  labels: string[];
  idle: boolean;
  removable: boolean;
  onCell: (row: number, cell: number | 'time', value: string) => void;
  onRemove: () => void;
}) {
  return (
<div className="nif-editor-actions">
  <input className="nif-in nif-num" type="number" step={0.01} value={row.time} disabled={idle}
         aria-label={`Key ${at} time`} title="Key time in seconds"
         onChange={e => onCell(at, 'time', e.target.value)} />
  {labels.map((label, i) => (
    <input key={i} className="nif-in nif-num" type="number" step="any" value={row.value[i] ?? ''} disabled={idle}
           aria-label={`Key ${at} ${label}`} title={label} onChange={e => onCell(at, i, e.target.value)} />
  ))}
  <button className="sidebar-action-btn" disabled={idle || !removable} aria-label={`Remove key ${at}`}
          onClick={onRemove}>
    Remove
  </button>
</div>
  );
}
