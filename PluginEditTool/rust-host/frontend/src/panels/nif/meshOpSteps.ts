import type { RefObject } from 'react';
import type { NifHost } from '../../core/backend';
import { describeShapeOpReport, replayMeshOps, runMeshOp, type MeshOp } from './meshOpsClient';
import type { MeshScratch } from './useMeshScratch';

export interface MeshStepContext {
  host: NifHost;
  nifPath: string;
  expectedSource: string;
  block: number;
  scratch: MeshScratch;
  sourceRef: RefObject<string>;
  opsRef: RefObject<MeshOp[]>;
  updateOps: (next: MeshOp[]) => void;
  setBusy: (busy: boolean) => void;
  appendLog: (line: string) => void;
  onDirtyChange: (dirty: boolean) => void;
}

export async function commitMeshOps({
  host, nifPath, block, scratch, sourceRef, opsRef, updateOps, setBusy, appendLog, onDirtyChange,
}: MeshStepContext, from: string, to: string) {
  const { stagingPath, clearStaging, settle, running } = scratch;
  const queued = opsRef.current;
  if (queued.length === 0) return { ok: true, text: '' };
  setBusy(true);
  running.current = true;
  try {
    const replayed = await replayMeshOps(host, from, block, queued, to, await stagingPath(), true, nifPath, sourceRef.current);
    if (!replayed.ok) {
      appendLog(`✗ mesh tools save refused -- ${replayed.text}`);
      return { ok: false, text: replayed.text };
    }
    appendLog(replayed.report?.failedChecks
      ? `✗ saved ${queued.length} mesh op(s) with failed checks`
      : `✓ saved ${queued.length} mesh op(s)`);
    updateOps([]);
    await clearStaging().catch(e => appendLog(`• mesh tools: temporary file not removed -- ${e instanceof Error ? e.message : String(e)}`));
    onDirtyChange(false);
    return { ok: true, text: replayed.text };
  } catch (e) {
    const message = e instanceof Error ? e.message : String(e);
    appendLog(`✗ mesh tools save failed -- ${message}`);
    return { ok: false, text: message };
  } finally {
    settle();
    setBusy(false);
  }
}

export async function applyMeshOp({
  host, nifPath, expectedSource, block, scratch, sourceRef, opsRef, updateOps, setBusy, appendLog, onDirtyChange,
}: MeshStepContext, op: MeshOp, pending: boolean) {
  const { stagingPath, settle, unmounted, running, discardWhenIdle } = scratch;
  setBusy(true);
  running.current = true;
  if (!pending) sourceRef.current = expectedSource;
  try {
    const out = await stagingPath();
    const input = pending ? out : nifPath;
    const report = await runMeshOp(host, input, out, block, op, true, nifPath, sourceRef.current);
    if (discardWhenIdle.current || unmounted.current) return;
    if (!report.ok) {
      appendLog(`✗ ${op.label} refused -- ${report.refusal}`);
      return;
    }
    if (report.changed === 'none') {
      const skipped = report.skipped && report.skipped !== 'none' ? ` (skipped ${report.skipped})` : '';
      appendLog(`${report.failedChecks ? '✗' : '•'} ${op.label}: nothing to change on block ${block}${skipped}${report.failedChecks ? ', with failed checks' : ''}`);
      return;
    }
    appendLog(`${report.failedChecks ? '✗' : '✓'} ${describeShapeOpReport(report)}`);
    updateOps([...opsRef.current, op]);
    onDirtyChange(true);
  } catch (e) {
    appendLog(`✗ ${op.label}: ${e instanceof Error ? e.message : String(e)}`);
  } finally {
    settle();
    setBusy(false);
  }
}

export async function undoMeshOp({
  host, nifPath, block, scratch, sourceRef, updateOps, setBusy, appendLog, onDirtyChange,
}: MeshStepContext, rest: MeshOp[]) {
  const { stagingPath, clearStaging, settle, running } = scratch;
  setBusy(true);
  running.current = true;
  try {
    if (rest.length === 0) {
      await clearStaging();
      updateOps([]);
      onDirtyChange(false);
      appendLog('↶ mesh tools: back to the saved file');
      return;
    }
    const staging = await stagingPath();
    const replayed = await replayMeshOps(host, nifPath, block, rest, staging, staging, true, nifPath, sourceRef.current);
    if (!replayed.ok) {
      appendLog(`✗ mesh tools undo refused -- ${replayed.text}`);
      return;
    }
    updateOps(rest);
    onDirtyChange(true);
    appendLog(replayed.report?.failedChecks
      ? `✗ mesh tools: ${rest.length} op(s) left to save, with failed checks`
      : `↶ mesh tools: ${rest.length} op(s) left to save`);
  } catch (e) {
    appendLog(`✗ mesh tools undo failed -- ${e instanceof Error ? e.message : String(e)}`);
  } finally {
    settle();
    setBusy(false);
  }
}
