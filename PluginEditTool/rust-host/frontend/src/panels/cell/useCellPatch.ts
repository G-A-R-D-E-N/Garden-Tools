import { useCallback, useRef, useState } from 'react';
import { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import { useCellEditCounts, usePrevisWarning, type useDialogs } from './cellPanelHooks';
import { preparePatchPlugin } from './cellPanelActions';
import { NEW_PATCH_NAME, ensureEditSession, preferredPatchTarget } from './patch/cellPatchTarget';
import { LS, setLS } from './cellStorage';

export interface CellPatchArgs {
  cellKey: string | undefined;
  refRevision: number;
  onChosen: () => void;
  appendLog: (line: string) => void;
  askForTarget: ReturnType<typeof useDialogs>['pickPlugin'];
}

export function useCellPatch({ cellKey, refRevision, onChosen, appendLog, askForTarget }: CellPatchArgs) {
  const gizmoPatchRef = useRef<string | null>(null);
  const [patchPlugin, setPatchPlugin] = useState(() => LS('gizmoPatch', ''));
  const previsWarningText = usePrevisWarning(patchPlugin || undefined, cellKey, refRevision);
  const [patchError, setPatchError] = useState<string | null>(null);
  const busyRef = useRef(false);
  const chooseSeqRef = useRef(0);
  const patchSessionsRef = useRef(new Map<string, number>());
  const ensureSession = useCallback(async (patch: string) => {
    const session = await ensureEditSession(getBackend(), patch, patchSessionsRef.current);
    if (session.error) {
      setPatchError(session.error);
      appendLog('✗ ' + session.error);
    }
    return session;
  }, [appendLog]);
  const { editCounts, refreshEditCounts } = useCellEditCounts(cellKey, gizmoPatchRef, appendLog, () => setPatchPlugin(''));

  const adoptTarget = (target: string) => {
    chooseSeqRef.current++;
    setLS('gizmoPatch', target);
    setPatchPlugin(target);
    gizmoPatchRef.current = target;
  };

  const choosePatch = async (): Promise<string | null> => {
    const defaultTarget = LS('gizmoPatch', '')
      || (cellKey ? await preferredPatchTarget(getBackend(), cellKey) : null)
      || 'CellEdits.esp';
    const picked = await askForTarget({
      title: 'Save cell edits into',
      description: 'Cell edits made this session are written here.',
      confirmLabel: 'Save into', defaultTarget, defaultNewName: NEW_PATCH_NAME,
    });
    if (!picked) return null;
    const seq = ++chooseSeqRef.current;
    const failure = await preparePatchPlugin(getBackend(), picked.target);
    if (seq !== chooseSeqRef.current) return null;
    setPatchError(failure);
    if (failure) { appendLog('✗ patch plugin: ' + failure); return null; }
    const session = await ensureSession(picked.target);
    if (seq !== chooseSeqRef.current || session.error) return null;
    gizmoPatchRef.current = picked.target;
    setLS('gizmoPatch', picked.target);
    setPatchPlugin(picked.target);
    onChosen();
    await refreshEditCounts(picked.target).catch(e => appendLog('✗ edit counts: ' + errorText(e)));
    return picked.target;
  };
  const ensurePatch = async (): Promise<string | null> => {
    const current = gizmoPatchRef.current;
    if (!current) return choosePatch();
    const failure = await preparePatchPlugin(getBackend(), current);
    setPatchError(failure);
    if (failure) { appendLog('✗ patch plugin: ' + failure); return null; }
    return current;
  };

  const exclusive = async (run: () => Promise<boolean>, label = 'edit'): Promise<boolean> => {
    if (busyRef.current) { appendLog(`x ${label} ignored -- another edit is running.`); return false; }
    busyRef.current = true;
    try { return await run(); } finally { busyRef.current = false; }
  };

  return {
    gizmoPatchRef, patchPlugin, previsWarningText, patchError, busyRef, patchSessionsRef, ensureSession,
    editCounts, refreshEditCounts, adoptTarget, choosePatch, ensurePatch, exclusive,
  };
}

export type CellPatch = ReturnType<typeof useCellPatch>;
