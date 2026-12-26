import type { NifConnectBlock } from '../../core/backend';
import { PARENTS } from './NifConnectOps';

export default function ConnectActions({ draft, busy, dirty, unchanged, onSave }: {
  draft: NifConnectBlock;
  busy: boolean;
  dirty: boolean;
  unchanged: boolean;
  onSave: () => void;
}) {
  const draftDirty = !unchanged;
  return (
    <div className="nif-cp-actions">
      <button className="papyrus-run" onClick={onSave} disabled={busy || dirty || unchanged || (draft.type === PARENTS && draft.points.some(p => p.rotation.every(v => v === 0) || !p.rotation.every(Number.isFinite)))}>Save</button>
      {dirty && <span>Save or discard the tree edits first.</span>}
      {draftDirty && !dirty && <span>Unsaved connect-point edits.</span>}
    </div>
  );
}
