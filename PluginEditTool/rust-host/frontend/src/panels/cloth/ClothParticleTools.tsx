import { ApplyNumber } from './ClothFields';
import type { BrushMode } from './ClothCanvas';
import { triangleOf, type ClothOp, type SimCloth } from './clothClient';
import type { ClothState } from './useCloth';

const BRUSHES: [BrushMode, string][] = [['select', 'Select'], ['erase', 'Deselect'], ['pin', 'Paint pins'], ['unpin', 'Erase pins']];

interface Props {
  state: ClothState;
  cloth: SimCloth;
  mode: BrushMode;
  brushRadius: number;
  onMode: (mode: BrushMode) => void;
  onBrushRadius: (radius: number) => void;
}

export default function ClothParticleTools({ state, cloth, mode, brushRadius, onMode, onBrushRadius }: Props) {
  const { selected, clothIndex, busy } = state;
  const indices = [...selected].sort((a, b) => a - b);
  const none = busy || !indices.length;
  const first = cloth.particles[indices[0]];
  const apply = (op: string, values: Record<string, unknown>) =>
    void state.addOps([{ op, cloth: clothIndex, indices, ...values }]);
  const select = (keep: (index: number) => boolean) =>
    state.setSelected(new Set(cloth.particles.flatMap((_, index) => keep(index) ? [index] : [])));

  const split = triangleOf(cloth.triangles, selected);
  const restructure = (op: ClothOp) => {
    state.setSelected(new Set());
    void state.addOps([{ cloth: state.clothIndex, ...op }]);
  };

  return (
    <section className="cloth-section" aria-label="Particles">
      <h4>Particles</h4>
      <div className="cloth-row" role="group" aria-label="Brush">
        {BRUSHES.map(([id, label]) => (
          <button key={id} className="sidebar-action-btn" aria-pressed={mode === id}
                  disabled={!cloth.canPin && (id === 'pin' || id === 'unpin')} onClick={() => onMode(id)}>{label}</button>
        ))}
      </div>
      <label className="cloth-field">Brush size
        <input type="range" min={4} max={120} value={brushRadius}
               onChange={event => onBrushRadius(Number(event.target.value))} />
      </label>
      <div className="cloth-row">
        <button className="sidebar-action-btn" onClick={() => select(() => true)}>All</button>
        <button className="sidebar-action-btn" onClick={() => select(() => false)}>None</button>
        <button className="sidebar-action-btn" onClick={() => select(i => cloth.particles[i].fixed)}>Pinned</button>
        <button className="sidebar-action-btn" onClick={() => select(i => !selected.has(i))}>Invert</button>
        <span className="nif-flabel">{indices.length} of {cloth.particles.length} selected</span>
      </div>
      <div className="cloth-row">
        <button className="sidebar-action-btn" disabled={none || !cloth.canPin}
                onClick={() => apply('pin', { pinned: true })}>Pin</button>
        <button className="sidebar-action-btn" disabled={none || !cloth.canPin}
                onClick={() => apply('pin', { pinned: false })}>Unpin</button>
      </div>
      <div className="cloth-row">
        <button className="sidebar-action-btn" disabled={state.busy || split < 0} title="Select the three corners of one triangle"
                onClick={() => restructure({ op: 'addParticle', triangle: split })}>Add particle in triangle</button>
        <button className="sidebar-action-btn" disabled={state.busy || none || indices.length === cloth.particles.length}
                onClick={() => restructure({ op: 'removeParticles', indices })}>Delete particles</button>
      </div>
      {cloth.canPin ? null : <span className="nif-flabel">This cloth has no reference vertex map, so its pins cannot change.</span>}
      <ApplyNumber label="Mass" action="Set mass" initial={first?.mass} disabled={none}
                   onApply={mass => apply('particles', { mass })} />
      <ApplyNumber label="Radius" action="Set radius" initial={first?.radius} disabled={none}
                   onApply={radius => apply('particles', { radius })} />
      <ApplyNumber label="Friction" action="Set friction" initial={first?.friction} disabled={none}
                   onApply={friction => apply('particles', { friction })} />
      <ApplyNumber label="Local range" action="Set range" initial={first?.maxDistance} disabled={none}
                   onApply={maxDistance => apply('localRange', { maxDistance })} />
    </section>
  );
}
