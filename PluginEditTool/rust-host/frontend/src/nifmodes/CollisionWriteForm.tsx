import { Trash2, Wrench } from 'lucide-react';
import { donorBodyText, type Shape } from './collisionModel';
import type { WriteAction, WriteForm } from './collisionWrite';
import type { CollisionDonor } from './useCollisionDonor';
import type { CollisionSource } from './useCollisionSource';

export interface WriteFormState extends WriteForm {
  setFromDonor: (fromDonor: boolean) => void;
  setShape: (shape: Shape) => void;
  setMass: (mass: string) => void;
  setOutPath: (outPath: string) => void;
}

export default function CollisionWriteForm({ source, donorState, form, busy, writeDisabled, onBrowseOut, onWrite }: {
  source: CollisionSource;
  donorState: CollisionDonor;
  form: WriteFormState;
  busy: boolean;
  writeDisabled: boolean;
  onBrowseOut: () => void;
  onWrite: (action: WriteAction) => void;
}) {
  const { nodes, node, setNode } = source;
  const { donor, donorBodies, donorBody, setDonorBody, loadDonor, editDonor, browseDonor } = donorState;
  const { fromDonor, setFromDonor, shape, setShape, mass, setMass, outPath, setOutPath } = form;
  return (
    <>
      <h4>Write collision</h4>
      <div className="nif-collision-form">
        <select aria-label="Node" value={node} onChange={e => setNode(e.target.value)} disabled={nodes.length === 0}>
          {nodes.length === 0 && <option value="">Load a NIF first</option>}
          {nodes.map(n => (
            <option key={n.name} value={n.name} disabled={n.shared}>
              {n.shared ? `${n.name} (name shared by several nodes)` : n.name}
            </option>
          ))}
        </select>
        <select aria-label="Source" value={fromDonor ? 'donor' : 'generated'} onChange={e => setFromDonor(e.target.value === 'donor')}>
          <option value="generated">Generated from this NIF</option>
          <option value="donor">Donor NIF body</option>
        </select>
        {fromDonor ? (
          <>
            <input aria-label="Donor NIF" value={donor} onChange={e => editDonor(e.target.value)} onBlur={() => loadDonor(donor)} placeholder="Donor .nif" />
            <button className="sidebar-action-btn" onClick={browseDonor} disabled={busy}>Donor…</button>
            {donorBodies.length > 0 && (
              <select aria-label="Donor body" value={donorBody} onChange={e => setDonorBody(Number(e.target.value))}>
                {donorBodies.map((system, i) => <option key={`${system.block}-${system.owner}`} value={i}>{donorBodyText(i, system)}</option>)}
              </select>
            )}
          </>
        ) : (
          <select aria-label="Shape" value={shape} onChange={e => setShape(e.target.value as Shape)}>
            <option value="box">Box (static)</option>
            <option value="hull">Convex hull</option>
            <option value="mesh">Mesh (static only)</option>
          </select>
        )}
        {!fromDonor && shape === 'hull' && (
          <input aria-label="Mass in kg" value={mass} onChange={e => setMass(e.target.value)} placeholder="Mass kg (blank = static)" />
        )}
      </div>
      <div className="nif-collision-row">
        <input aria-label="Save As NIF" value={outPath} onChange={e => setOutPath(e.target.value)} placeholder="New .nif path (never the source)" />
        <button className="sidebar-action-btn" onClick={onBrowseOut} disabled={busy}>Save As…</button>
        <button className="papyrus-run" onClick={() => onWrite('set')} disabled={writeDisabled}>
          <Wrench size={13} /> Add or replace collision
        </button>
        <button className="sidebar-action-btn" onClick={() => onWrite('remove')} disabled={writeDisabled}>
          <Trash2 size={13} /> Remove collision
        </button>
      </div>
    </>
  );
}
