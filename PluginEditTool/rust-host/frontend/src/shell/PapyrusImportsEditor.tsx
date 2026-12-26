import { ArrowDown, ArrowUp, X } from 'lucide-react';

const splitImports = (value: string) => value.split(';').map(p => p.trim()).filter(Boolean);

interface Props {
  value: string;
  onChange: (value: string) => void;
  onAdd?: () => void;
}

export default function PapyrusImportsEditor({ value, onChange, onAdd }: Props) {
  const items = splitImports(value);
  const commit = (next: string[]) => onChange(next.join(';'));
  const move = (i: number, d: number) => {
    const next = [...items];
    [next[i], next[i + d]] = [next[i + d], next[i]];
    commit(next);
  };
  return (
    <div className="settings-field">
      <div className="settings-field-head">
        <span className="settings-label">Papyrus Base Imports</span>
        {onAdd && <button className="settings-btn" onClick={onAdd}>Add folder…</button>}
      </div>
      {items.length === 0 ? (
        <span className="settings-hint">No extra script source roots.</span>
      ) : (
        <ul className="settings-chips">
          {items.map((p, i) => (
            <li key={`${i}:${p}`} className="settings-chip">
              <span className="settings-chip-rank">{i + 1}</span>
              <span className="settings-chip-path" title={p}>{p}</span>
              <button className="settings-icon-btn" title="Move up" aria-label={`Move up ${p}`}
                disabled={i === 0} onClick={() => move(i, -1)}><ArrowUp size={13} /></button>
              <button className="settings-icon-btn" title="Move down" aria-label={`Move down ${p}`}
                disabled={i === items.length - 1} onClick={() => move(i, 1)}><ArrowDown size={13} /></button>
              <button className="settings-icon-btn" title="Remove" aria-label={`Remove ${p}`}
                onClick={() => commit(items.filter((_, j) => j !== i))}><X size={13} /></button>
            </li>
          ))}
        </ul>
      )}
      <span className="settings-hint">Extra script source roots, highest priority first.</span>
    </div>
  );
}
