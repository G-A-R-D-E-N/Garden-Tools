import type { Dispatch, SetStateAction } from 'react';
import type { HkxCharacterSaveTargets } from './hkxCharacterClient';

export default function HkxCharacterSaveFields({ targets, onChange, off }: {
  targets: HkxCharacterSaveTargets;
  onChange: Dispatch<SetStateAction<HkxCharacterSaveTargets>>;
  off: boolean;
}) {
  const setTarget = (key: keyof HkxCharacterSaveTargets) => (e: { target: { value: string } }) =>
    onChange(t => ({ ...t, [key]: e.target.value }));
  return (
    <>
      <div className="hkx-field">
        <span className="hkx-field-label">Skeleton output path</span>
        <input value={targets.skeletonOut} disabled={off} aria-label="Plan skeleton out"
               placeholder="Skeleton out path (empty saves in place)" onChange={setTarget('skeletonOut')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Skeleton edits JSON</span>
        <input value={targets.edits} disabled={off} aria-label="Plan skeleton edits"
               placeholder='Skeleton edits JSON, e.g. [{"kind":"rename","bone":2,"name":"Skull"}]' onChange={setTarget('edits')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Ragdoll output path</span>
        <input value={targets.ragdollOut} disabled={off} aria-label="Plan ragdoll out"
               placeholder="Ragdoll out path" onChange={setTarget('ragdollOut')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Ragdoll edits JSON</span>
        <input value={targets.ragdollEdits} disabled={off} aria-label="Plan ragdoll edits"
               placeholder='Ragdoll edits JSON, e.g. {"bodies":[{"body":0,"mass":2}]}' onChange={setTarget('ragdollEdits')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Mapper output path</span>
        <input value={targets.mapperOut} disabled={off} aria-label="Plan mapper out"
               placeholder="Mapper out path" onChange={setTarget('mapperOut')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Mapper edits JSON</span>
        <input value={targets.mapperEdits} disabled={off} aria-label="Plan mapper edits"
               placeholder='Mapper edits JSON list, e.g. [{"kind":"recompute_row","row":0}]' onChange={setTarget('mapperEdits')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Mapper index</span>
        <input value={targets.mapperIndex} disabled={off} aria-label="Plan mapper index"
               placeholder="Mapper index in the file (default 0)" onChange={setTarget('mapperIndex')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Skinned NIF source</span>
        <input value={targets.skin} disabled={off} aria-label="Plan skin nif"
               placeholder="Skinned .nif source" onChange={setTarget('skin')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Skinned NIF output path</span>
        <input value={targets.skinOut} disabled={off} aria-label="Plan skin out"
               placeholder="Skinned .nif out path" onChange={setTarget('skinOut')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Skin edits JSON</span>
        <input value={targets.skinEdits} disabled={off} aria-label="Plan skin edits"
               placeholder='Skin edits JSON list, e.g. [{"kind":"copy_bone","block":3,"from_bone":1,"to_bone":2}]' onChange={setTarget('skinEdits')} />
      </div>
      <label className="hkx-check">
        <input type="checkbox" checked={targets.overwrite} disabled={off} aria-label="Plan overwrite"
               onChange={e => onChange(t => ({ ...t, overwrite: e.target.checked }))} />
        Replace out files that already exist
      </label>
    </>
  );
}
