import { useRef, useState } from 'react';
import type { NifConnectBlock, NifHost } from '../../core/backend';
import { errorText } from '../../core/errors';
import { useDialogs } from '../../core/useDialogs';
import { connectOps } from './NifConnectOps';
import type { ConnectFocus } from './NifConnectOps';

function clampIndex(index: number, count: number): number {
  return Math.max(0, Math.min(index, count - 1));
}

export function useConnectDraft(nif: NifHost, nifPath: string, onFocusPoint: ((focus: ConnectFocus | null) => void) | undefined) {
  const [blocks, setBlocks] = useState<NifConnectBlock[]>([]);
  const [selected, setSelected] = useState(0);
  const [draft, setDraft] = useState<NifConnectBlock | null>(null);
  const [status, setStatus] = useState('');
  const [busy, setBusy] = useState(false);
  const selectedRef = useRef(0);
  const loadSeq = useRef(0);
  const { confirm: askConfirm } = useDialogs();
  const isDraftDirty = () => {
    const orig = blocks[selectedRef.current];
    const d = draft;
    return !!(d && orig && connectOps(orig, d).length > 0);
  };
  const confirmDiscardDraft = async () => {
    if (!isDraftDirty()) return true;
    return askConfirm({
      title: 'Discard unsaved connect-point edits?',
      danger: true,
      confirmLabel: 'Discard',
      message: 'Your connect-point changes are not saved yet. Continuing will throw them away.',
    });
  };

  const load = async (index: number) => {
    const mySeq = ++loadSeq.current;
    setBusy(true);
    try {
      const raw = await nif.ConnectPoints(nifPath);
      if (mySeq !== loadSeq.current) return;
      const parsed = JSON.parse(raw) as NifConnectBlock[] | { error: string };
      if (!Array.isArray(parsed)) throw new Error(parsed.error);
      setBlocks(parsed);
      const picked = clampIndex(index, parsed.length);
      selectedRef.current = picked;
      setSelected(picked);
      setDraft(parsed[picked] ?? null);
      setStatus(parsed.length ? '' : 'No connect point blocks in this NIF.');
    } catch (e) {
      if (mySeq !== loadSeq.current) return;
      setBlocks([]);
      setDraft(null);
      setStatus('Could not read connect points: ' + errorText(e));
    } finally {
      if (mySeq === loadSeq.current) setBusy(false);
    }
  };

  const pick = async (index: number) => {
    if (index === selected) return;
    if (!await confirmDiscardDraft()) return;
    selectedRef.current = index;
    setSelected(index);
    setDraft(blocks[index] ?? null);
    setStatus('');
    onFocusPoint?.(null);
  };

  const edit = (change: (block: NifConnectBlock) => NifConnectBlock) => setDraft(d => (d ? change(d) : d));

  return {
    blocks, selected, selectedRef, draft, status, setStatus, busy, setBusy, confirmDiscardDraft, load, pick, edit,
  };
}
