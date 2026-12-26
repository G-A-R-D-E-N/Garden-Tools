import { forwardRef, useEffect, useImperativeHandle, useRef, useState } from 'react';
import { Wrench } from 'lucide-react';
import type { NifHost } from '../../core/backend';
import { MeshBuildRow, MeshCleanupRow } from './MeshToolRows';
import { applyMeshOp, commitMeshOps, undoMeshOp } from './meshOpSteps';
import type { MeshOp } from './meshOpsClient';
import { useMeshForm } from './useMeshForm';
import { useMeshScratch } from './useMeshScratch';

export interface MeshToolsHandle {
  hasPending(): boolean;
  busy(): boolean;
  commit(from?: string, to?: string): Promise<{ ok: boolean; text: string }>;
  reset(): void;
}

interface Props {
  host: NifHost;
  nifPath: string;
  expectedSource?: string;
  shapes: { id: number; name: string }[];
  appendLog: (line: string) => void;
  onDirtyChange: (dirty: boolean) => void;
  onBusyChange: (busy: boolean) => void;
}

const MeshTools = forwardRef<MeshToolsHandle, Props>(function MeshTools(
  { host, nifPath, expectedSource = '', shapes, appendLog, onDirtyChange, onBusyChange }, ref,
) {
  const [block, setBlock] = useState(-1);
  const [ops, setOps] = useState<MeshOp[]>([]);
  const opsRef = useRef<MeshOp[]>([]);
  const sourceRef = useRef(expectedSource);
  const scratch = useMeshScratch(host, nifPath);
  const { clearStaging, running, discardWhenIdle } = scratch;
  const updateOps = (next: MeshOp[]) => {
    opsRef.current = next;
    setOps(next);
  };
  const [busy, setBusy] = useState(false);
  const pending = ops.length > 0;
  const idle = block < 0 || busy;
  const form = useMeshForm(shapes, block);

  useEffect(() => { onBusyChange(busy); }, [busy, onBusyChange]);

  const context = { host, nifPath, expectedSource, block, scratch, sourceRef, opsRef, updateOps, setBusy, appendLog, onDirtyChange };

  useImperativeHandle(ref, () => ({
    hasPending: () => opsRef.current.length > 0,
    busy: () => busy,
    reset: () => {
      updateOps([]);
      if (running.current) discardWhenIdle.current = true;
      else void clearStaging().catch(e => appendLog(`Mesh scratch cleanup failed: ${e instanceof Error ? e.message : String(e)}`));
      onDirtyChange(false);
    },
    commit: async (from = nifPath, to = nifPath) => {
      if (busy) return { ok: false, text: 'a mesh op is still running' };
      return commitMeshOps(context, from, to);
    },
  }), [appendLog, block, busy, host, nifPath, expectedSource, onDirtyChange, ops]);

  const run = async (op: MeshOp) => {
    if (idle) return;
    await applyMeshOp(context, op, pending);
  };

  const undo = async () => {
    if (busy || !pending) return;
    const rest = ops.slice(0, -1);
    await undoMeshOp(context, rest);
  };

  return (
    <div className="nif-meshtools">
      <div className="nif-flags-head">
        <span className="nif-flabel"><Wrench size={12} /> Mesh tools</span>
        <select className="nif-in" value={block} disabled={busy || pending} aria-label="Mesh tools shape"
                onChange={e => setBlock(Number(e.target.value))}>
          <option value={-1}>Select a shape…</option>
          {shapes.map(s => <option key={s.id} value={s.id}>{s.id}: {s.name || '(unnamed)'}</option>)}
        </select>
      </div>
      <MeshCleanupRow form={form} busy={busy} idle={idle} run={run} pending={pending} undo={undo} />
      <MeshBuildRow form={form} busy={busy} idle={idle} run={run} />
      <span className={`nif-dirty-count ${pending ? 'on' : ''}`}>
        {pending ? `${ops.length} mesh op${ops.length > 1 ? 's' : ''} pending save` : 'No mesh changes'}
      </span>
    </div>
  );
});

export default MeshTools;
