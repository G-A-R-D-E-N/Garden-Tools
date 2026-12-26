import type { NifConnectBlock, NifHost } from '../../core/backend';
import { errorText } from '../../core/errors';
import { CHILDREN, type connectOps } from './NifConnectOps';
import type { ConnectFocus } from './NifConnectOps';

function allFinite(block: NifConnectBlock): boolean {
  if (block.type === CHILDREN) return true;
  return block.points.every(p => Number.isFinite(p.scale) && p.rotation.every(Number.isFinite) && p.translation.every(Number.isFinite));
}

export async function saveConnect({
  nif, nifPath, draft, original, ops, expectedSource, index, load, onSaved, onFocusPoint, setBusy, setStatus,
}: {
  nif: NifHost;
  nifPath: string;
  draft: NifConnectBlock | null;
  original: NifConnectBlock | undefined;
  ops: ReturnType<typeof connectOps>;
  expectedSource: string;
  index: number;
  load: (index: number) => Promise<void>;
  onSaved: (() => void) | undefined;
  onFocusPoint: ((focus: ConnectFocus | null) => void) | undefined;
  setBusy: (busy: boolean) => void;
  setStatus: (status: string) => void;
}) {
  if (!draft || !original || ops.length === 0) return;
  if (!allFinite(draft)) {
    setStatus('Every number must be a finite value.');
    return;
  }
  setBusy(true);
  try {
    const out = await nif.ApplyConnectPoints(nifPath, JSON.stringify(ops), nifPath, false, expectedSource);
    if (!out.startsWith('connect points OK')) {
      setStatus(out);
      setBusy(false);
      return;
    }
    const message = `Saved ${ops.length} change(s).`;
    await load(index);
    onSaved?.();
    onFocusPoint?.(null);
    setStatus(message);
  } catch (e) {
    setStatus('Save failed: ' + errorText(e));
    setBusy(false);
  }
}
