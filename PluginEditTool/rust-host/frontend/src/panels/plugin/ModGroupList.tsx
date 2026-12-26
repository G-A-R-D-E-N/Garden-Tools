import { Hash, Trash2 } from 'lucide-react';
import type { ModGroup } from '../../core/backend';

interface Props {
  group: ModGroup;
  busy: boolean;
  onToggle: (name: string, enabled: boolean) => void;
  onUpdateCrcs: (name: string) => void;
  onRemove: (name: string) => void;
}

export function ModGroupCard({ group, busy, onToggle, onUpdateCrcs, onRemove }: Props) {
  return (
    <div className={`modgroups-group ${group.active ? 'active' : ''}`}>
      <div className="modgroups-group-head">
        <label>
          <input type="checkbox" checked={group.enabled} disabled={busy}
                 onChange={e => onToggle(group.name, e.target.checked)} />
          <strong>{group.name}</strong>
        </label>
        <span className={`modgroups-badge ${group.valid ? 'ok' : 'off'}`}>
          {group.active ? 'active' : group.valid ? 'valid, disabled' : 'not valid'}
        </span>
        <button className="masters-mini-btn" disabled={busy} title="Update CRCs of this group"
                onClick={() => onUpdateCrcs(group.name)}>
          <Hash size={12} />
        </button>
        {group.source === 'file' ? (
          <span className="modgroups-badge off" title="Read from a .modgroups file beside a loaded plugin">file</span>
        ) : (
          <button className="masters-mini-btn" disabled={busy} title="Delete this group" onClick={() => onRemove(group.name)}>
            <Trash2 size={12} />
          </button>
        )}
      </div>
      <ul className="modgroups-items">
        {group.items.map(item => (
          <li key={item.file} className={item.loaded ? '' : 'missing'}>
            <span>{item.forbidden ? '! ' : ''}{item.file}</span>
            <span className="modgroups-crc">
              {item.crcs.length ? item.crcs.join(', ') : 'no CRC'}
              {item.currentCrc ? ` (loaded ${item.currentCrc})` : item.loaded ? '' : ' (not loaded)'}
            </span>
          </li>
        ))}
      </ul>
      {(group.messages ?? []).map((m, i) => (
        <div key={i} className={`modgroups-message ${m.level}`}>{m.text}</div>
      ))}
    </div>
  );
}
