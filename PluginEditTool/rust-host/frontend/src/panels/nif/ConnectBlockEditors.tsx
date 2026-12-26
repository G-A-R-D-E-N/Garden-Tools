import { Plus, Trash2 } from 'lucide-react';
import type { NifConnectBlock, NifConnectChildrenBlock, NifConnectParentsBlock, NifConnectPoint } from '../../core/backend';
import { CHILDREN, PARENTS } from './NifConnectOps';
import PointRow from './connectPointFields';
import { replaceAt } from '../fomod/fomodModel';
import type { ConnectFocus } from './NifConnectOps';

function newPoint(): NifConnectPoint {
  return { parent: '', name: '', rotation: [1, 0, 0, 0], translation: [0, 0, 0], scale: 1 };
}

interface EditorProps {
  busy: boolean;
  edit: (change: (block: NifConnectBlock) => NifConnectBlock) => void;
}

export function ConnectBlockList({ blocks, selected, busy, onPick }: {
  blocks: NifConnectBlock[];
  selected: number;
  busy: boolean;
  onPick: (index: number) => void;
}) {
  return (
    <div className="nif-cp-list">
      {blocks.map((b, i) => (
        <button key={b.block} className={`papyrus-mode ${i === selected ? 'active' : ''}`} disabled={busy} onClick={() => onPick(i)}>
          {b.name || `block ${b.block}`} · {b.type === PARENTS ? `${b.points.length} point(s)` : `${b.names.length} child(ren)`}
        </button>
      ))}
    </div>
  );
}

export function ParentsEditor({ draft, busy, edit, onFocusPoint }: EditorProps & {
  draft: NifConnectParentsBlock;
  onFocusPoint: ((focus: ConnectFocus | null) => void) | undefined;
}) {
  const setPoint = (index: number, patch: Partial<NifConnectPoint>) => edit(b =>
    b.type === PARENTS ? { ...b, points: replaceAt(b.points, index, { ...b.points[index], ...patch }) } : b);

  const removePoint = (index: number) => {
    edit(b => (b.type === PARENTS ? { ...b, points: b.points.filter((_, k) => k !== index) } : b));
    onFocusPoint?.(null);
  };

  const addPoint = () => edit(b => (b.type === PARENTS ? { ...b, points: [...b.points, newPoint()] } : b));

  return (
    <div className="nif-cp-body">
      {draft.points.map((point, i) => (
        <PointRow key={i} point={point} index={i} disabled={busy}
                  onChange={patch => setPoint(i, patch)} onRemove={() => removePoint(i)}
                  onFocus={() => onFocusPoint?.({ block: draft.block, index: i })} />
      ))}
      <button className="sidebar-action-btn" disabled={busy} onClick={addPoint}><Plus size={12} /> Add point</button>
    </div>
  );
}

export function ChildrenEditor({ draft, busy, edit }: EditorProps & { draft: NifConnectChildrenBlock }) {
  const setChildren = (patch: Partial<NifConnectChildrenBlock>) => edit(b =>
    (b.type === CHILDREN ? { ...b, ...patch } : b));

  return (
    <div className="nif-cp-body">
      <label><input type="checkbox" checked={draft.skinned} disabled={busy} onChange={e => setChildren({ skinned: e.target.checked })} /> Skinned</label>
      {draft.names.map((name, i) => (
        <div key={i} className="nif-cp-row">
          <input value={name} disabled={busy} onChange={e => setChildren({ names: replaceAt(draft.names, i, e.target.value) })} />
          <button className="sidebar-action-btn" aria-label={`Remove child ${i + 1}`} disabled={busy}
                  onClick={() => setChildren({ names: draft.names.filter((_, k) => k !== i) })}>
            <Trash2 size={12} />
          </button>
        </div>
      ))}
      <button className="sidebar-action-btn" disabled={busy} onClick={() => setChildren({ names: [...draft.names, ''] })}>
        <Plus size={12} /> Add child
      </button>
    </div>
  );
}
