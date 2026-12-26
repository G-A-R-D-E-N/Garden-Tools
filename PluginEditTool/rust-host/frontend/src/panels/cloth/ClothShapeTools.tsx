import { useState } from 'react';
import { ApplyNumber, NumberField } from './ClothFields';
import { parseNumber } from './clothClient';
import type { Collidable, Point, SimCloth } from './clothClient';
import type { ClothState } from './useCloth';

function CapsuleEditor({ state, capsule }: { state: ClothState; capsule: Collidable }) {
  const tapered = capsule.shape === 'tapered';
  const [text, setText] = useState(() => [
    ...(capsule.start ?? []), ...(capsule.end ?? []), capsule.radius, capsule.endRadius,
  ].map(String));
  const labels = ['Start X', 'Start Y', 'Start Z', 'End X', 'End Y', 'End Z', 'Start radius', 'End radius'];
  const values = text.slice(0, tapered ? 8 : 7).map(parseNumber);
  const apply = () => {
    const v = values as number[];
    void state.addOps([{
      op: 'capsule', collidable: capsule.index, start: v.slice(0, 3) as Point, end: v.slice(3, 6) as Point,
      radius: v[6], ...(tapered ? { endRadius: v[7] } : {}),
    }]);
  };
  return (
    <>
      <div className="cloth-grid">
        {values.map((_, i) => (
          <NumberField key={labels[i]} label={!tapered && i === 6 ? 'Capsule radius' : labels[i]} value={text[i]}
                       onChange={value => setText(current => current.map((old, at) => at === i ? value : old))} />
        ))}
      </div>
      <button className="sidebar-action-btn" disabled={state.busy || values.includes(null)} onClick={apply}>Set capsule</button>
    </>
  );
}

export default function ClothShapeTools({ state, cloth }: { state: ClothState; cloth: SimCloth }) {
  const [chosen, setChosen] = useState<number | null>(null);
  const capsules = (state.view?.collidables ?? []).filter(c => c.shape && cloth.collidables.includes(c.index));
  const capsule = capsules.find(c => c.index === chosen) ?? capsules[0];
  const spare = (state.view?.collidables ?? []).find(c => c.shape && !cloth.collidables.includes(c.index));
  const reshape = (op: string, collidable: number) => void state.addOps([{ op, cloth: state.clothIndex, collidable }]);
  const { template } = cloth;
  const sim = (values: Record<string, unknown>) => void state.addOps([{ op: 'sim', cloth: state.clothIndex, ...values }]);
  const axis = ['X', 'Y', 'Z'];

  return (
    <>
      <section className="cloth-section" aria-label="Capsules">
        <h4>Collision capsules</h4>
        {capsule ? (
          <>
            <select className="nif-in" aria-label="Capsule" value={capsule.index}
                    onChange={event => setChosen(Number(event.target.value))}>
              {capsules.map(c => <option key={c.index} value={c.index}>{c.name || `Capsule ${c.index}`}</option>)}
            </select>
            <CapsuleEditor key={JSON.stringify(capsule)} state={state} capsule={capsule} />
            <div className="cloth-row">
              <button className="sidebar-action-btn" disabled={state.busy}
                      onClick={() => reshape('addCapsule', capsule.index)}>Copy capsule</button>
              <button className="sidebar-action-btn" disabled={state.busy}
                      onClick={() => reshape('removeCapsule', capsule.index)}>Remove capsule</button>
            </div>
          </>
        ) : <span className="nif-flabel">This cloth collides with no capsules.</span>}
        {!capsule && spare ? (
          <button className="sidebar-action-btn" disabled={state.busy}
                  onClick={() => reshape('addCapsule', spare.index)}>Copy a capsule from another cloth</button>
        ) : null}
      </section>
      <section className="cloth-section" aria-label="Simulation">
        <h4>Simulation</h4>
        {axis.map((name, i) => (
          <ApplyNumber key={`${state.clothIndex}${name}`} label={`Gravity ${name}`} action={`Set gravity ${name}`}
                       initial={template.gravity[i]} disabled={state.busy}
                       onApply={value => sim({ gravity: template.gravity.map((old, at) => at === i ? value : old) })} />
        ))}
        <ApplyNumber key={`${state.clothIndex}damping`} label="Damping" action="Set damping" initial={template.damping}
                     disabled={state.busy} onApply={damping => sim({ damping })} />
        <ApplyNumber key={`${state.clothIndex}tolerance`} label="Collision tolerance" action="Set tolerance"
                     initial={template.collisionTolerance} disabled={state.busy}
                     onApply={collisionTolerance => sim({ collisionTolerance })} />
        {template.subSteps === undefined ? null : (
          <>
            <ApplyNumber key={`${state.clothIndex}steps`} label="Sub-steps" action="Set sub-steps" initial={template.subSteps}
                         disabled={state.busy} onApply={subSteps => sim({ subSteps })} />
            <ApplyNumber key={`${state.clothIndex}iterations`} label="Solve iterations" action="Set iterations"
                         initial={template.iterations} disabled={state.busy} onApply={iterations => sim({ iterations })} />
          </>
        )}
      </section>
    </>
  );
}
