import { MESH_OPS, type MeshOp } from './meshOpsClient';
import type { MeshForm } from './useMeshForm';

interface RowProps {
  form: MeshForm;
  busy: boolean;
  idle: boolean;
  run: (op: MeshOp) => void;
}

export function MeshCleanupRow({ form, busy, idle, run, pending, undo }: RowProps & { pending: boolean; undo: () => void }) {
  const {
    ratio, setRatio, maxInfluences, setMaxInfluences, pruneThreshold, setPruneThreshold, setCopySource, sources, source,
    influencesOk, pruneOk,
  } = form;
  return (
    <div className="nif-editor-actions">
      <button className="sidebar-action-btn" disabled={idle} onClick={() => run(MESH_OPS.weld)}>
        Weld vertices
      </button>
      <button className="sidebar-action-btn" disabled={idle} onClick={() => run(MESH_OPS.degenerate)}>
        Remove degenerate
      </button>
      <button className="sidebar-action-btn" disabled={idle} onClick={() => run(MESH_OPS.unused)}>
        Remove unused
      </button>
      <button className="sidebar-action-btn" disabled={idle || !(ratio > 0 && ratio < 1)}
              onClick={() => run({ ...MESH_OPS.simplify, ratio })}>
        Simplify
      </button>
      <input className="nif-in nif-num" type="number" min={0.05} max={0.95} step={0.05} value={ratio}
             disabled={busy} title="Simplify: target fraction of the triangles"
             onChange={e => setRatio(Number(e.target.value))} />
      <button className="sidebar-action-btn" disabled={idle} onClick={() => run(MESH_OPS.sanitize)}>
        Sanitize normals
      </button>
      <button className="sidebar-action-btn" disabled={idle} onClick={() => run(MESH_OPS.normalize)}>
        Normalize weights
      </button>
      <button className="sidebar-action-btn" disabled={idle || !influencesOk}
              onClick={() => run({ ...MESH_OPS.limit, maxInfluences })}>
        Limit influences
      </button>
      <input className="nif-in nif-num" type="number" min={1} max={4} step={1} value={maxInfluences}
             disabled={busy} title="Limit influences: most bones a vertex keeps"
             onChange={e => setMaxInfluences(Number(e.target.value))} />
      <button className="sidebar-action-btn" disabled={idle || !pruneOk}
              onClick={() => run({ ...MESH_OPS.prune, pruneThreshold })}>
        Prune weights
      </button>
      <input className="nif-in nif-num" type="number" min={0} max={0.95} step={0.01} value={pruneThreshold}
             disabled={busy} title="Prune weights: weights below this are dropped"
             onChange={e => setPruneThreshold(Number(e.target.value))} />
      <select className="nif-in" value={source} disabled={busy} title="Copy weights: source shape"
              onChange={e => setCopySource(Number(e.target.value))}>
        <option value={-1}>Copy from…</option>
        {sources.map(s => <option key={s.id} value={s.id}>{s.id}: {s.name || '(unnamed)'}</option>)}
      </select>
      <button className="sidebar-action-btn" disabled={idle || source < 0}
              onClick={() => run({ ...MESH_OPS.copy, sourceBlock: source })}>
        Copy weights
      </button>
      <button className="sidebar-action-btn" disabled={!pending || busy} onClick={undo}
              title="Undo the last mesh op">
        Undo op
      </button>
    </div>
  );
}

export function MeshBuildRow({ form, busy, idle, run }: RowProps) {
  const {
    trisText, setTrisText, distance, setDistance, loopAText, setLoopAText, loopBText, setLoopBText, normalText, setNormalText,
    offset, setOffset, edgesText, setEdgesText, width, setWidth, tris, loopA, loopB, normal, edges, extrudeOk, bridgeOk,
    knifeOk, bevelOk,
  } = form;
  return (
    <div className="nif-editor-actions">
      <input className="nif-in" type="text" value={trisText} disabled={busy} placeholder="triangles: 0, 1, 2"
             title="Extrude faces: triangle indices" onChange={e => setTrisText(e.target.value)} />
      <input className="nif-in nif-num" type="number" step={0.05} value={distance} disabled={busy}
             title="Extrude faces: distance along the vertex normals" onChange={e => setDistance(Number(e.target.value))} />
      <button className="sidebar-action-btn" disabled={idle || !extrudeOk}
              onClick={() => run({ ...MESH_OPS.extrude, tris: tris ?? [], distance })}>
        Extrude faces
      </button>
      <input className="nif-in" type="text" value={loopAText} disabled={busy} placeholder="loop A: 0, 1, 2"
             title="Bridge loops: first vertex loop" onChange={e => setLoopAText(e.target.value)} />
      <input className="nif-in" type="text" value={loopBText} disabled={busy} placeholder="loop B: 4, 5, 6"
             title="Bridge loops: second vertex loop, same length" onChange={e => setLoopBText(e.target.value)} />
      <button className="sidebar-action-btn" disabled={idle || !bridgeOk}
              onClick={() => run({ ...MESH_OPS.bridge, loopA: loopA ?? [], loopB: loopB ?? [] })}>
        Bridge loops
      </button>
      <input className="nif-in" type="text" value={normalText} disabled={busy}
             title="Knife plane: normal x, y, z" onChange={e => setNormalText(e.target.value)} />
      <input className="nif-in nif-num" type="number" step={0.05} value={offset} disabled={busy}
             title="Knife plane: offset along the normal" onChange={e => setOffset(Number(e.target.value))} />
      <button className="sidebar-action-btn" disabled={idle || !knifeOk}
              onClick={() => run({ ...MESH_OPS.knife, normal: normal ?? [0, 0, 1], offset })}>
        Knife plane
      </button>
      <input className="nif-in" type="text" value={edgesText} disabled={busy} placeholder="edges: 0-1, 1-2"
             title="Cut loop and Bevel edges: vertex pairs" onChange={e => setEdgesText(e.target.value)} />
      <button className="sidebar-action-btn" disabled={idle || edges === null}
              onClick={() => run({ ...MESH_OPS.cutLoop, edges: edges ?? [] })}>
        Cut loop
      </button>
      <input className="nif-in nif-num" type="number" step={0.05} value={width} disabled={busy}
             title="Bevel edges: chamfer width, above 0 and below 0.5" onChange={e => setWidth(Number(e.target.value))} />
      <button className="sidebar-action-btn" disabled={idle || !bevelOk}
              onClick={() => run({ ...MESH_OPS.bevel, edges: edges ?? [], width })}>
        Bevel edges
      </button>
    </div>
  );
}
