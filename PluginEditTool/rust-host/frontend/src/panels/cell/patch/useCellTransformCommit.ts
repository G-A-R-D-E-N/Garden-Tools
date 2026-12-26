import { useCallback, useLayoutEffect, useRef, type Dispatch, type MutableRefObject, type SetStateAction } from 'react';
import type { CellHost, CellPlacedReference, CellReferencesResult } from '../../../core/backend';
import { recordModChange } from '../../../core/modChangeLedger';
import { errorText, saveFailureText } from '../../../core/errors';
import { ensureEditSession, envRefreshWarning, replyFailed } from './cellPatchTarget';

type SaveHost = {
  SavePlugin(plugin: string, path: string): Promise<string>;
  OpenPlugin?(plugin: string): Promise<string>;
};

export interface TransformCommitDeps {
  getCell: () => CellHost | null | undefined;
  getBackend: () => SaveHost | null | undefined;
  activeCellKey: MutableRefObject<string | undefined>;
  loadSeq: MutableRefObject<number>;
  activeResult: MutableRefObject<CellReferencesResult | null>;
  busyRef: MutableRefObject<boolean>;
  appendLog: (line: string) => void;
  exclusive: (run: () => Promise<boolean>, label?: string) => Promise<boolean>;
  ensurePatch: () => Promise<string | null>;
  refreshEditCounts: (patch: string) => Promise<unknown>;
  setResult: Dispatch<SetStateAction<CellReferencesResult | null>>;
  setSelected: Dispatch<SetStateAction<CellPlacedReference | null>>;
  setRefRevision: Dispatch<SetStateAction<number>>;
  reloadReferences?: () => Promise<unknown>;
}

interface MovePair {
  ref: CellPlacedReference;
  original: CellPlacedReference;
}

export function transformOf(r: CellPlacedReference) {
  return { x: r.position.x, y: r.position.y, z: r.position.z, rx: r.rotation.x, ry: r.rotation.y, rz: r.rotation.z };
}

export function scaleChange(next: number, previous: number): { scale: number | null } | null {
  return next === previous ? null : { scale: next === 1 ? null : next };
}

async function callCell(
  c: CellHost, method: string, args: unknown[], sessionId: number | null,
): Promise<string> {
  const call = (c as unknown as Record<string, unknown>)[method] as (...values: unknown[]) => Promise<string>;
  return call.apply(c, sessionId === null ? args : [...args, sessionId]);
}

function editStampOf(reply: string): string | undefined {
  try {
    return (JSON.parse(reply) as { editStamp?: string } | null)?.editStamp;
  } catch {
    return undefined;
  }
}

async function writePoses(c: CellHost, patch: string, pairs: MovePair[], sessionId: number | null) {
  const edits = pairs.map(({ ref, original }) => ({
    formKey: ref.formKey,
    changes: { transform: transformOf(ref), shownTransform: transformOf(original), ...scaleChange(ref.scale, original.scale) },
  }));
  const reply = await callCell(c, 'EditPlacedReferences', [patch, edits], sessionId);
  if (replyFailed(reply)) throw new Error(reply);
  return { editStamp: editStampOf(reply) };
}

export function followsMove(references: CellPlacedReference[], moved: ReadonlyMap<string, unknown>): boolean {
  const byKey = new Map(references.map(r => [r.formKey, r]));
  return references.some(r => moved.has(r.formKey) && (r.splineConnections ?? []).some(target => {
    const other = byKey.get(target);
    return other === undefined || !!other.spline;
  }));
}

function collectPairs(refs: CellPlacedReference[], result: CellReferencesResult | null): MovePair[] {
  return refs.flatMap(ref => {
    const original = result?.references?.find(item => item.formKey === ref.formKey);
    return original ? [{ ref, original }] : [];
  });
}

function pairName(pairs: MovePair[]): string {
  return pairs.length === 1 ? (pairs[0].ref.editorId || pairs[0].ref.formKey) : `${pairs.length} references`;
}

function moveStillCurrent(d: TransformCommitDeps, cellKey: string, version: number): boolean {
  return d.activeCellKey.current === cellKey && d.loadSeq.current === version;
}

function recordSavedMove(d: TransformCommitDeps, patch: string, cellKey: string, name: string) {
  const cellName = d.activeResult.current?.cellEditorId || cellKey || 'Cell';
  recordModChange({
    category: 'cell',
    label: `${patch} (${cellName})`,
    detail: `Moved ${name}`,
    pluginName: patch,
    relativePath: patch,
    needsSave: false,
  });
}

// Constraint: undo, never rewrite the shown pose; the patch may hold other values than the view.
export async function restoreMove(
  d: Pick<TransformCommitDeps, 'appendLog'>, c: CellHost, patch: string, editStamp: string | undefined, sessionId: number | null,
) {
  try {
    const reply = editStamp
      ? await callCell(c, 'UndoCellEdit', [patch, sessionId, editStamp], null)
      : await callCell(c, 'UndoCellEdit', [patch], sessionId);
    if (replyFailed(reply)) throw new Error(reply);
  } catch (restoreError) {
    d.appendLog('✗ Could not restore the unsaved move. Reload or discard the patch before continuing: ' + errorText(restoreError));
  }
}

// Constraint: after a failed move the meshes are stale until the cell is read again.
async function reloadFailedMove(d: TransformCommitDeps, cellKey: string, version: number) {
  if (moveStillCurrent(d, cellKey, version)) {
    await d.reloadReferences?.().catch(e => d.appendLog('✗ reload failed: ' + errorText(e)));
  }
}

async function commitPoses(
  d: TransformCommitDeps, c: CellHost, backend: SaveHost, patch: string, pairs: MovePair[], name: string, cellKey: string,
  version: number,
): Promise<boolean> {
  let written: { editStamp: string | undefined } | null = null;
  let sessionId: number | null = null;
  try {
    const session = await ensureEditSession(backend, patch);
    if (session.error) {
      d.appendLog('✗ ' + session.error);
      await reloadFailedMove(d, cellKey, version);
      return false;
    }
    sessionId = session.sessionId;
    written = await writePoses(c, patch, pairs, sessionId);
    const saveMsg = await backend.SavePlugin(patch, '');
    d.appendLog(`• moved ${name} -> ${patch}`);
    if (saveFailureText(saveMsg)) throw new Error(saveMsg);
    const warning = envRefreshWarning(saveMsg);
    if (warning) d.appendLog('✗ data reload after save: ' + warning);
    recordSavedMove(d, patch, cellKey, name);
  } catch (e) {
    d.appendLog('✗ move failed: ' + errorText(e));
    if (written) await restoreMove(d, c, patch, written.editStamp, sessionId);
    await reloadFailedMove(d, cellKey, version);
    return false;
  } finally {
    await d.refreshEditCounts(patch).catch(e => d.appendLog('✗ edit counts: ' + errorText(e)));
  }
  return true;
}

async function runExclusiveMove(
  d: TransformCommitDeps, c: CellHost, backend: SaveHost, pairs: MovePair[], name: string, cellKey: string, version: number,
): Promise<boolean> {
  return d.exclusive(async () => {
    const patch = await d.ensurePatch();
    if (!patch) { d.appendLog('x move not saved -- no patch plugin chosen.'); return false; }
    if (d.activeCellKey.current !== cellKey || d.loadSeq.current !== version) return false;
    return commitPoses(d, c, backend, patch, pairs, name, cellKey, version);
  });
}

function applyMovedReferences(d: TransformCommitDeps, pairs: MovePair[], cellKey: string): Map<string, CellPlacedReference> {
  const byKey = new Map(pairs.map(p => [p.ref.formKey, p.ref]));
  const apply = (item: CellPlacedReference): CellPlacedReference => {
    const next = byKey.get(item.formKey);
    return next ? { ...item, position: { ...next.position }, rotation: { ...next.rotation }, scale: next.scale } : item;
  };
  d.setResult(prev => prev && prev.cellFormKey === cellKey ? { ...prev, references: prev.references?.map(apply) } : prev);
  d.setSelected(prev => prev && byKey.has(prev.formKey) ? apply(prev) : prev);
  d.setRefRevision(r => r + 1);
  return byKey;
}

export default function useCellTransformCommit(deps: TransformCommitDeps) {
  const depsRef = useRef(deps);
  useLayoutEffect(() => { depsRef.current = deps; });

  return useCallback(async (refs: CellPlacedReference[]) => {
    const d = depsRef.current;
    const c = d.getCell();
    const backend = d.getBackend();
    if (!c || !backend) return;
    const cellKey = d.activeCellKey.current;
    const version = d.loadSeq.current;
    const pairs = collectPairs(refs, d.activeResult.current);
    if (pairs.length === 0) return;
    if (d.busyRef.current) { d.appendLog('x move not saved -- another edit is running.'); return; }
    if (cellKey === undefined) return;
    const name = pairName(pairs);
    const moved = await runExclusiveMove(d, c, backend, pairs, name, cellKey, version);
    if (!moved || !moveStillCurrent(d, cellKey, version)) return;
    const byKey = applyMovedReferences(d, pairs, cellKey);
    if (d.reloadReferences && followsMove(d.activeResult.current?.references ?? [], byKey)) {
      await d.reloadReferences().catch(e => d.appendLog('✗ reload failed: ' + errorText(e)));
    }
  }, []);
}
