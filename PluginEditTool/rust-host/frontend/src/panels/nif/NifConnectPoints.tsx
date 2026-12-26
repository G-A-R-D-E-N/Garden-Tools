import { useEffect, useRef } from 'react';
import { RefreshCw } from 'lucide-react';
import type { NifHost } from '../../core/backend';
import { CHILDREN, PARENTS, connectOps, type ConnectFocus } from './NifConnectOps';
import ConnectActions from './ConnectActions';
import { ChildrenEditor, ConnectBlockList, ParentsEditor } from './ConnectBlockEditors';
import { saveConnect } from './connectSave';
import { useConnectDraft } from './useConnectDraft';
import './NifConnectPoints.css';

export type { ConnectFocus } from './NifConnectOps';

interface Props {
  nif: NifHost;
  nifPath: string;
  dirty: boolean;
  reloadKey?: number;
  expectedSource?: string;
  onSaved?: () => void;
  onFocusPoint?: (focus: ConnectFocus | null) => void;
  onDirtyChange?: (dirty: boolean) => void;
}

export default function NifConnectPoints({ nif, nifPath, dirty, reloadKey, expectedSource = '', onSaved, onFocusPoint, onDirtyChange }: Props) {
  const {
    blocks, selected, selectedRef, draft, status, setStatus, busy, setBusy, confirmDiscardDraft, load, pick, edit,
  } = useConnectDraft(nif, nifPath, onFocusPoint);
  const reloadKeyRef = useRef(reloadKey);

  const pathRef = useRef('');
  useEffect(() => {
    const pathChanged = nifPath !== pathRef.current;
    const keyChanged = reloadKey !== reloadKeyRef.current;
    if (!pathChanged && !keyChanged) return;
    let live = true;
    void (async () => {
      if (!await confirmDiscardDraft()) return;
      if (!live) return;
      pathRef.current = nifPath;
      reloadKeyRef.current = reloadKey;
      await load(selectedRef.current);
    })();
    return () => { live = false; };
  }, [nif, nifPath, reloadKey]);

  const original = blocks[selected];
  const ops = draft && original ? connectOps(original, draft) : [];
  const draftDirty = ops.length > 0;

  useEffect(() => {
    onDirtyChange?.(draftDirty);
    return () => onDirtyChange?.(false);
  }, [draftDirty, onDirtyChange]);

  const save = () => saveConnect({
    nif, nifPath, draft, original, ops, expectedSource, index: selectedRef.current, load, onSaved, onFocusPoint, setBusy, setStatus,
  });

  return (
    <section className="nif-cp">
      <div className="nif-cp-head">
        <span>Connect points</span>
        <button className="sidebar-action-btn" onClick={() => void (async () => {
          if (!await confirmDiscardDraft()) return;
          await load(selectedRef.current);
        })()} disabled={busy}>
          <RefreshCw size={12} /> Reload
        </button>
      </div>
      {blocks.length > 0 && <ConnectBlockList blocks={blocks} selected={selected} busy={busy} onPick={i => void pick(i)} />}
      {draft?.type === PARENTS && <ParentsEditor draft={draft} busy={busy} edit={edit} onFocusPoint={onFocusPoint} />}
      {draft?.type === CHILDREN && <ChildrenEditor draft={draft} busy={busy} edit={edit} />}
      {draft && <ConnectActions draft={draft} busy={busy} dirty={dirty} unchanged={ops.length === 0} onSave={() => void save()} />}
      {status && <div className="nif-cp-status">{status}</div>}
    </section>
  );
}
