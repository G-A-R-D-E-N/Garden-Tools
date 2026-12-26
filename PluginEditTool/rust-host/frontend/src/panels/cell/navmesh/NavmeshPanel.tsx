import type { GenerateSettings, NavmeshController, NavTool } from './navmeshShared';
import './NavmeshPanel.css';

const TOOLS: { id: NavTool; label: string; hint: string }[] = [
  { id: 'vertex', label: 'Vertices', hint: 'Click selects a vertex (Shift adds); drag moves the selected vertices' },
  { id: 'edge', label: 'Edges', hint: 'Click selects an edge; Mark cover or Clear cover sets cover on a border edge' },
  { id: 'triangle', label: 'Triangles', hint: 'Click selects a triangle (Shift adds)' },
  { id: 'add', label: 'Add vertex', hint: 'Click a surface to add a vertex there' },
];

const FIELDS: { key: keyof GenerateSettings; label: string; step: number }[] = [
  { key: 'cellSize', label: 'Cell size', step: 4 },
  { key: 'agentHeight', label: 'Agent height', step: 8 },
  { key: 'agentRadius', label: 'Agent radius', step: 1 },
  { key: 'maxClimb', label: 'Max climb', step: 1 },
  { key: 'maxSlope', label: 'Max slope', step: 1 },
];

function SelectionActions({ c }: { c: NavmeshController }) {
  const sel = c.selection;
  const off = c.busy;
  return (
    <div className="navmesh-row">
      <button className="papyrus-copy" disabled={off || sel.vertices.length !== 3} onClick={c.makeTriangleFromSelection}>Make triangle</button>
      <button className="papyrus-copy" disabled={off || (sel.triangles.length === 0 && sel.vertices.length === 0)} onClick={c.deleteSelection}>Delete selected</button>
      <button className="papyrus-copy" disabled={off || !sel.edge} onClick={c.flipSelectedEdge}>Flip edge</button>
      <button className="papyrus-copy" disabled={off || c.selectedCover === null}
        title="Only a border edge can carry cover" onClick={c.toggleCoverSelectedEdge}>
        {c.selectedCover ? 'Clear cover' : 'Mark cover'}
      </button>
      <button className="papyrus-copy" disabled={off || sel.triangles.length === 0} onClick={c.togglePreferredSelection}>Toggle preferred</button>
      <button className="papyrus-copy" disabled={off || sel.vertices.length === 0 || !c.current} onClick={c.dropToGround}>Drop to ground</button>
    </div>
  );
}

function AnalysisActions({ c }: { c: NavmeshController }) {
  const off = c.busy;
  return (
    <div className="navmesh-row">
      <button className="papyrus-copy" disabled={off || !c.current} onClick={c.findCover}>Find cover edges</button>
      <button className="papyrus-copy" disabled={off || !c.current} onClick={c.finalize}>Finalize</button>
      <button className="papyrus-copy" disabled={off || !c.current} onClick={c.check}>Check navmesh</button>
      <button className="papyrus-copy" disabled={off} onClick={c.audit} title="Audit cell navmesh seams, broken links, and disconnected islands">Audit seams &amp; islands</button>
      <button className="papyrus-copy" disabled={off || !c.current} onClick={c.removeNavmesh}>
        {c.master ? 'Sink and disable' : c.confirmDelete ? 'Confirm delete' : 'Delete navmesh'}
      </button>
    </div>
  );
}

function ProblemList({ c }: { c: NavmeshController }) {
  return (
    <ul className="navmesh-problems" aria-label="Navmesh problems">
      {c.problems.map((p, i) => (
        <li key={i} className={'navmesh-problem navmesh-' + p.Severity}>
          <button className="papyrus-copy" onClick={() => c.selectProblem(p)}>{p.Code}</button> {p.Description}
        </li>
      ))}
    </ul>
  );
}

export default function NavmeshPanel({ c }: { c: NavmeshController }) {
  const counts = c.model ? `${c.model.vertices.length} vertices, ${c.model.triangles.length} triangles` : 'no navmesh loaded';
  const off = c.busy;
  return (
    <div className="navmesh-panel glass-panel" role="region" aria-label="Navmesh editor">
      <div className="navmesh-head">
        <strong>Navmesh</strong>
        <span className="navmesh-counts">{counts}{c.dirty ? ' (unsaved)' : ''}</span>
        <button className="papyrus-copy" onClick={() => c.setActive(false)} title="Leave navmesh mode (Ctrl+E)">Close</button>
      </div>

      <div className="navmesh-row">
        <select aria-label="Navmesh" value={c.current ?? ''} disabled={off || c.navmeshes.length === 0}
          onChange={e => c.choose(e.target.value)}>
          {c.navmeshes.length === 0 && <option value="">No navmesh in this cell</option>}
          {c.navmeshes.map(n => <option key={n.formKey} value={n.formKey}>{n.formKey} ({n.triangleCount} tris)</option>)}
        </select>
        {!c.readOnly && <button className="papyrus-copy" disabled={off} onClick={c.create}>New navmesh</button>}
      </div>
      {c.master && c.current && (
        <div className="navmesh-note">This navmesh belongs to a master. Edits are saved as an override in your patch; it cannot be deleted, only sunk and disabled.</div>
      )}

      <div className="navmesh-row" role="group" aria-label="Select mode">
        {TOOLS.filter(t => !c.readOnly || t.id !== 'add').map(t => (
          <button key={t.id} className={'papyrus-copy' + (c.tool === t.id ? ' navmesh-on' : '')} title={t.hint}
            aria-pressed={c.tool === t.id} onClick={() => c.setTool(t.id)}>{t.label}</button>
        ))}
      </div>

      {c.readOnly && <div className="navmesh-note">Navmeshes are view only: this host cannot edit, generate or check them yet.</div>}
      {!c.readOnly && <SelectionActions c={c} />}

      {!c.readOnly && <>
        <div className="navmesh-row">
          <button className="papyrus-copy" disabled={off || !c.canUndo} onClick={c.undo}>Undo</button>
          <button className="papyrus-copy" disabled={off || !c.canRedo} onClick={c.redo}>Redo</button>
          <button className="papyrus-copy" disabled={off || !c.dirty} onClick={() => void c.save()}>Save navmesh</button>
          <button className="papyrus-copy" disabled={off || !c.dirty} onClick={c.discard}>Discard</button>
        </div>

        <fieldset className="navmesh-gen" disabled={off}>
          <legend>Generate from collision</legend>
          {FIELDS.map(f => (
            <label key={f.key}>{f.label}
              <input type="number" step={f.step} value={c.settings[f.key]}
                onChange={e => c.setSettings({ ...c.settings, [f.key]: Number(e.target.value) })} />
            </label>
          ))}
          <button className="papyrus-copy" onClick={c.generate}>Generate navmesh</button>
        </fieldset>

        <AnalysisActions c={c} />
      </>}

      {c.message && <div className="navmesh-message" role="status">{c.message}</div>}
      {c.problems.length > 0 && <ProblemList c={c} />}
      <div className="navmesh-keys"><kbd>Ctrl+E</kbd> leave · <kbd>Del</kbd> delete · <kbd>Esc</kbd> clear · <kbd>Ctrl+Z</kbd> undo</div>
    </div>
  );
}
