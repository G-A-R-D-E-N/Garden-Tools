import type { NifHost } from '../../core/backend';
import { applyPose, describePoseApplyReport, listPoses, type PoseEntry } from './poseToolsClient';

const message = (e: unknown) => (e instanceof Error ? e.message : String(e));

interface PoseContext {
  nif: NifHost;
  nifPath: string;
  block: number;
  library: string;
  pose: string;
  expectedSource: string;
  appendLog: (line: string) => void;
  onSaved: (result: string) => void;
  setBusy: (busy: boolean) => void;
  setError: (error: string) => void;
}

export async function listPoseLibrary({ nif, nifPath, block, library, pose, appendLog, setBusy, setError }: PoseContext,
  setPoses: (poses: PoseEntry[]) => void, setPose: (pose: string) => void) {
  setBusy(true);
  setError('');
  try {
    const read = await listPoses(nif, library.trim(), nifPath || null,block >= 0 ? block : null);
    setPoses(read);
    setPose(read.some(entry => entry.name === pose) ? pose : (read[0]?.name ?? ''));
    appendLog(`✓ pose library: ${read.length} pose${read.length === 1 ? '' : 's'}`);
  } catch (e) {
    setError(message(e));
    appendLog(`✗ pose list refused -- ${message(e)}`);
  } finally {
    setBusy(false);
  }
}

export async function applyChosenPose({ nif, nifPath, block, library, pose, expectedSource, appendLog, onSaved, setBusy, setError }: PoseContext) {
  setBusy(true);
  setError('');
  try {
    const report = await applyPose(nif, nifPath, block, library.trim(), pose, expectedSource);
    if (!report.ok) {
      setError(report.refusal);
      appendLog(`✗ apply pose refused -- ${report.refusal}`);
      return;
    }
    appendLog(`✓ ${describePoseApplyReport(pose, report)}`);
    onSaved(report.saved);
  } catch (e) {
    setError(message(e));
    appendLog(`✗ apply pose failed -- ${message(e)}`);
  } finally {
    setBusy(false);
  }
}
