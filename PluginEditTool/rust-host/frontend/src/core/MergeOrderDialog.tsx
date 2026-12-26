import { useEffect, useState } from 'react';
import { ArrowDown, ArrowUp, X } from 'lucide-react';
import { errorText } from './errors';
import './MergeOrderDialog.css';
import { focusOnMount } from './overlay';

export interface MergeOrderRequest {
  title: string;
  description?: string;
  confirmLabel?: string;
  exclude?: string;
  loadPlugins: () => Promise<string[]>;
}

const sameList = (a: string[], b: string[]) => a.length === b.length && a.every((name, i) => name === b[i]);

function useLoadedOrder(req: MergeOrderRequest) {
  const [loadOrder, setLoadOrder] = useState<string[]>([]);
  const [order, setOrder] = useState<string[]>([]);
  const [note, setNote] = useState('');

  useEffect(() => {
    let cancelled = false;
    req.loadPlugins().then(list => {
      if (cancelled) return;
      const names = list.filter(name => name.toLowerCase() !== (req.exclude ?? '').toLowerCase());
      setLoadOrder(names);
      setOrder(names);
    }).catch(e => { if (!cancelled) setNote('Could not read the load order: ' + errorText(e)); });
    return () => { cancelled = true; };
  }, [req]);

  return { loadOrder, order, setOrder, note };
}

export default function MergeOrderDialog({ req, onResolve }: { req: MergeOrderRequest; onResolve: (order: string[] | null) => void }) {
  const [left, setLeft] = useState<string[]>([]);
  const [expanded, setExpanded] = useState(false);
  const [dragFrom, setDragFrom] = useState<number | null>(null);
  const { loadOrder, order, setOrder, note } = useLoadedOrder(req);

  const picked = order.filter(name => !left.includes(name));
  const changed = !sameList(order, loadOrder) || left.length > 0;
  const canConfirm = !changed || picked.length >= 2;

  const move = (from: number, to: number) => {
    if (to < 0 || to >= order.length || from === to) return;
    const next = [...order];
    const [item] = next.splice(from, 1);
    next.splice(to, 0, item);
    setOrder(next);
  };
  const toggle = (name: string) => setLeft(current => current.includes(name) ? current.filter(n => n !== name) : [...current, name]);
  const reset = () => { setOrder(loadOrder); setLeft([]); };
  const confirm = () => { if (canConfirm) onResolve(changed ? picked : []); };

  return (
    <div className="ptd-overlay" onClick={() => onResolve(null)}>
      <div
        className="ptd-modal glass-panel mod-modal" role="dialog" aria-modal="true" aria-label={req.title}
        onClick={e => e.stopPropagation()}
        tabIndex={-1} ref={focusOnMount}
        onKeyDown={e => { if (e.key === 'Escape') { e.stopPropagation(); onResolve(null); } }}
      >
        <div className="ptd-header">
          <span className="ptd-title">{req.title}</span>
          <button className="ptd-close" onClick={() => onResolve(null)} title="Cancel (Esc)"><X size={15} /></button>
        </div>
        {req.description && <div className="ptd-desc">{req.description}</div>}
        <div className="mod-bar">
          <button className="ptd-btn" aria-expanded={expanded} onClick={() => setExpanded(open => !open)}>Set merge order</button>
          <span className="mod-state">
            {changed ? `Custom order: ${picked.length} plugin(s)` : 'Merge order: load order (default)'}
          </span>
          {changed && <button className="ptd-btn" onClick={reset}>Reset to load order</button>}
        </div>
        {expanded && (
          <MergeOrderList
            order={order} left={left} dragFrom={dragFrom} emptyText={note || 'No editable plugins are loaded.'}
            onDragFrom={setDragFrom} onMove={move} onToggle={toggle}
          />
        )}
        {!expanded && note && <div className="ptd-note ptd-note-warn">{note}</div>}
        {changed && picked.length < 2 && <div className="ptd-note ptd-note-warn">Pick at least two plugins, or reset to load order.</div>}
        <div className="ptd-actions">
          <span className="ptd-keys">Esc to cancel</span>
          <button className="ptd-btn" onClick={() => onResolve(null)}>Cancel</button>
          <button className="ptd-btn ptd-btn-primary" onClick={confirm} disabled={!canConfirm}>{req.confirmLabel ?? 'OK'}</button>
        </div>
      </div>
    </div>
  );
}

function MergeOrderList({ order, left, dragFrom, emptyText, onDragFrom, onMove, onToggle }: {
  order: string[];
  left: string[];
  dragFrom: number | null;
  emptyText: string;
  onDragFrom: (from: number | null) => void;
  onMove: (from: number, to: number) => void;
  onToggle: (name: string) => void;
}) {
  return (
    <>
      <div className="ptd-desc">The first plugin loses and the last wins. Untick a plugin to leave it out.</div>
      <ol className="mod-list" aria-label="Merge order">
        {order.length === 0 ? <li className="ptd-note">{emptyText}</li> : order.map((name, i) => (
          <li
            key={name}
            className={`mod-row${dragFrom === i ? ' dragging' : ''}`}
            draggable
            onDragStart={() => onDragFrom(i)}
            onDragOver={e => e.preventDefault()}
            onDrop={e => { e.preventDefault(); if (dragFrom !== null) onMove(dragFrom, i); onDragFrom(null); }}
            onDragEnd={() => onDragFrom(null)}
          >
            <input type="checkbox" aria-label={name} checked={!left.includes(name)} onChange={() => onToggle(name)} />
            <span className="mod-name">{name}</span>
            <button className="ptd-btn" aria-label={`Move ${name} up`} disabled={i === 0} onClick={() => onMove(i, i - 1)}><ArrowUp size={12} /></button>
            <button className="ptd-btn" aria-label={`Move ${name} down`} disabled={i === order.length - 1} onClick={() => onMove(i, i + 1)}><ArrowDown size={12} /></button>
          </li>
        ))}
      </ol>
    </>
  );
}
