import { useState } from 'react';
import { AlertTriangle, Play } from 'lucide-react';
import type { NifHost } from '../core/backend';
import { useDialogs } from '../core/useDialogs';
import CollisionBodies from './CollisionBodies';
import CollisionWriteForm from './CollisionWriteForm';
import { normal, type Shape } from './collisionModel';
import { writeCollision, type WriteAction } from './collisionWrite';
import { useCollisionDonor } from './useCollisionDonor';
import { useCollisionSource } from './useCollisionSource';
import './Collision.css';

export type { CollisionBody, CollisionConstraint, CollisionInfo, CollisionShape, CollisionSystem } from './collisionModel';

function useWriteForm() {
  const [fromDonor, setFromDonor] = useState(false);
  const [shape, setShape] = useState<Shape>('box');
  const [mass, setMass] = useState('');
  const [outPath, setOutPath] = useState('');
  return { fromDonor, setFromDonor, shape, setShape, mass, setMass, outPath, setOutPath };
}

export default function Collision({ nif, appendLog }: { nif: NifHost | undefined; appendLog: (line: string) => void }) {
  const [output, setOutput] = useState('');
  const [busy, setBusy] = useState(false);
  const { confirm: askConfirm } = useDialogs();
  const source = useCollisionSource(nif, setBusy, appendLog);
  const donorState = useCollisionDonor(nif, setOutput);
  const form = useWriteForm();

  if (!nif) return <div className="nif-view-empty">NIF bridge unavailable.</div>;

  const { path, loadedPath, info, nodes, node, error, editPath, browseSource, load } = source;
  const { outPath, setOutPath } = form;
  const browseOut = async () => { const p = await nif.BrowseForSave('Save NIF as', 'NIF mesh (*.nif)|*.nif'); if (p) setOutPath(p); };
  const write = (action: WriteAction) =>
    writeCollision(action, { nif, source, form, donorState, askConfirm, setOutput, setBusy, appendLog });

  const nodeShared = nodes.some(n => n.name === node && n.shared);
  const writeDisabled = busy || !node || nodeShared || !outPath.trim() || !loadedPath || normal(path) !== normal(loadedPath);
  return (
    <div className="nif-collision">
      <div className="nif-collision-warning">
        <AlertTriangle size={14} /> Authored collision has not been tested in the game until the owner confirms it. Compressed mesh collision is static only.
      </div>
      <div className="nif-collision-row">
        <input aria-label="NIF path" value={path} onChange={e => editPath(e.target.value)} placeholder="Path to a .nif" />
        <button className="sidebar-action-btn" onClick={browseSource} disabled={busy}>NIF…</button>
        <button className="papyrus-run" onClick={load} disabled={busy || !path.trim()}><Play size={13} /> Load collision</button>
      </div>
      {error && <div className="nif-collision-error">{error}</div>}
      {info && <CollisionBodies info={info} />}
      <CollisionWriteForm source={source} donorState={donorState} form={form} busy={busy} writeDisabled={writeDisabled}
        onBrowseOut={browseOut} onWrite={write} />
      {output && <pre className="nif-collision-output">{output}</pre>}
    </div>
  );
}
