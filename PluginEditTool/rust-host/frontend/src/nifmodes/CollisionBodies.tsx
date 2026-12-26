import { ISSUE_TEXT, normalizeCollisionInfo, type CollisionInfo, type CollisionSystem } from './collisionModel';

function CollisionSystemCard({ system }: { system: CollisionSystem }) {
  return (
    <div className="nif-collision-system">
      <div className="nif-collision-note">
        Node {system.node || '(not linked)'} · physics system block {system.block}
        {system.owned && ` · collision object block ${system.owner}`} · body id {system.bodyId}
      </div>
      {system.error && <div className="nif-collision-error">Could not decode this system: {system.error}</div>}
      {system.bodies.length > 0 && (
        <table className="nif-collision-table">
          <thead>
            <tr><th>Body</th><th>Motion</th><th>Mass (kg)</th><th>Layer</th><th>Material CRCs</th><th>Shape</th><th>Vertices</th><th>Triangles</th></tr>
          </thead>
          <tbody>
            {system.bodies.map(body => (
              <tr key={body.index}>
                <td>{body.index}</td>
                <td>{body.motion}</td>
                <td>{body.motion === 'dynamic' ? body.mass.toFixed(3) : '--'}</td>
                <td>{body.layerName || body.layer}</td>
                <td>{body.materialCrcs.join(', ')}</td>
                <td>{body.shape.kind}</td>
                <td>{body.shape.vertices}</td>
                <td>{body.shape.triangles}</td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
      {system.constraints.length > 0 && (
        <ul>{system.constraints.map((c, i) => <li key={i}>{c.kind}: body {c.child} to body {c.parent}</li>)}</ul>
      )}
      {system.unsupported.length > 0 && (
        <ul className="nif-collision-error">
          {system.unsupported.map(u => <li key={u.object}>Unsupported shape {u.class} (object {u.object})</li>)}
        </ul>
      )}
    </div>
  );
}

export default function CollisionBodies({ info }: { info: CollisionInfo }) {
  const systems = normalizeCollisionInfo(info).systems;
  return (
    <>
      <h4>Bodies</h4>
      {systems.length === 0 && <p className="nif-collision-note">This NIF has no collision.</p>}
      {systems.map(system => <CollisionSystemCard key={`${system.block}-${system.owner}`} system={system} />)}
      <h4>Lint findings</h4>
      {info.findings.length === 0 && <p className="nif-collision-note">No lint findings.</p>}
      <ul>
        {info.findings.map(f => <li key={`${f.issue}-${f.block}`}>{ISSUE_TEXT[f.issue] ?? f.issue} (block {f.block})</li>)}
      </ul>
    </>
  );
}
