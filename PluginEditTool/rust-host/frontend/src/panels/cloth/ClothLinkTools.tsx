import { useState } from 'react';
import { ApplyNumber } from './ClothFields';
import { linksWithin, parseNumber, type ClothSet, type SimCloth } from './clothClient';
import type { ClothState } from './useCloth';

const ADDABLE = new Set(['hclStandardLinkConstraintSet', 'hclStretchLinkConstraintSet']);

function setStiffness(set: ClothSet): number | undefined {
  if (set.stiffness !== undefined) return set.stiffness;
  if (!set.links.length) return undefined;
  let sum = 0;
  for (const link of set.links) sum += link[link.length - 1] ?? 0;
  return sum / set.links.length;
}

export default function ClothLinkTools({ state, cloth }: { state: ClothState; cloth: SimCloth }) {
  const { selected, clothIndex, busy } = state;
  const pair = [...selected].sort((a, b) => a - b);
  const [initialStiffness, setInitialStiffness] = useState<Record<number, string>>({});

  return (
    <section className="cloth-section" aria-label="Constraints">
      <h4>Constraints</h4>
      <span className="nif-flabel">With particles selected, changes reach only the links inside the selection.</span>
      {cloth.sets.map(set => {
        const inside = linksWithin(set, selected);
        const scoped = selected.size > 0;
        const stiffness = setStiffness(set);
        const canAdd = ADDABLE.has(set.class) || set.class === 'hclBendStiffnessConstraintSet';
        const emptySet = set.count === 0;
        const seedText = initialStiffness[set.index] ?? '0.5';
        const seedValue = parseNumber(seedText);
        const seedValid = seedValue !== null && seedValue >= 0;
        const seedPayload = emptySet && seedValue !== null ? { stiffness: seedValue } : {};
        return (
          <div className="cloth-set" key={set.index} aria-label={set.name} role="group">
            <span className="nif-flabel">{set.name} ({set.count}{scoped && set.links.length ? `, ${inside.length} selected` : ''})</span>
            {stiffness === undefined ? null : (
              <ApplyNumber key={`${clothIndex}:${set.index}`} label="Stiffness" action="Set stiffness"
                           initial={stiffness} disabled={busy || (scoped && !inside.length)}
                           onApply={value => void state.addOps([{
                             op: 'linkStiffness', cloth: clothIndex, set: set.index, stiffness: value,
                             ...(scoped ? { indices: inside } : {}),
                           }])} />
            )}
            {emptySet && canAdd ? (
              <label className="cloth-field">
                Initial stiffness
                <input className="nif-in nif-num" aria-label="Initial stiffness" value={seedText}
                       disabled={busy}
                       onChange={event => setInitialStiffness(prev => ({ ...prev, [set.index]: event.target.value }))} />
              </label>
            ) : null}
            <div className="cloth-row">
              {set.links.length ? (
                <button className="sidebar-action-btn" disabled={busy || !inside.length || inside.length === set.count}
                        onClick={() => void state.addOps([{ op: 'removeLinks', cloth: clothIndex, set: set.index, indices: inside }])}>
                  Remove links
                </button>
              ) : null}
              {ADDABLE.has(set.class) ? (
                <button className="sidebar-action-btn" disabled={busy || pair.length !== 2 || (emptySet && !seedValid)}
                        onClick={() => void state.addOps([{
                          op: 'addLink', cloth: clothIndex, set: set.index, a: pair[0], b: pair[1], ...seedPayload,
                        }])}>
                  Link the two selected
                </button>
              ) : null}
              {set.class === 'hclBendStiffnessConstraintSet' ? (
                <button className="sidebar-action-btn" disabled={busy || pair.length !== 2 || (emptySet && !seedValid)}
                        onClick={() => void state.addOps([{
                          op: 'addBend', cloth: clothIndex, set: set.index, a: pair[0], b: pair[1], ...seedPayload,
                        }])}>
                  Bend across the two selected
                </button>
              ) : null}
            </div>
          </div>
        );
      })}
    </section>
  );
}
