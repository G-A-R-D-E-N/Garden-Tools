import type { CharacterPaths } from './useCharacterPaths';

export default function HkxCharacterPathFields({ paths, off }: { paths: CharacterPaths; off: boolean }) {
  const { effective, setPath } = paths;
  return (
    <>
      <div className="hkx-field">
        <span className="hkx-field-label">Skeleton (.hkx)</span>
        <input value={effective.skeleton} disabled={off} aria-label="Character skeleton hkx"
               placeholder="Rig file (.hkx) of the character" onChange={setPath('skeleton')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Ragdoll (.hkx)</span>
        <input value={effective.ragdoll} disabled={off} aria-label="Character ragdoll hkx"
               placeholder="Ragdoll .hkx (optional, empty means the skeleton file)" onChange={setPath('ragdoll')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Mapper (.hkx)</span>
        <input value={effective.mapper} disabled={off} aria-label="Character mapper hkx"
               placeholder="Mapper file (.hkx, optional, empty means the ragdoll or skeleton file)" onChange={setPath('mapper')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Skinned body (.nif)</span>
        <input value={effective.bodyNif} disabled={off} aria-label="Character body nif"
               placeholder="Skinned body .nif (optional)" onChange={setPath('bodyNif')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Skeleton rig (.nif)</span>
        <input value={effective.skeletonNif} disabled={off} aria-label="Character skeleton nif"
               placeholder="Rig .nif for helper bones (optional)" onChange={setPath('skeletonNif')} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Project file (.hkx)</span>
        <input value={effective.projectHkx} disabled={off} aria-label="Character project hkx"
               placeholder="Project file for the clip links (optional, Data-relative, e.g. Actors/Foo/Foo.hkx)" onChange={setPath('projectHkx')} />
      </div>
      <details className="hkx-override">
        <summary>{paths.summary}</summary>
        <div className="hkx-override-body">
          <div className="hkx-field">
            <span className="hkx-field-label">Data folder</span>
            <input value={paths.shownDataFolder} disabled={off} aria-label="Character data folder"
                   placeholder="Data folder for the clip links (needs the project file)"
                   onChange={paths.setDataFolder} />
          </div>
          <div className="hkx-field">
            <span className="hkx-field-label">MO2 instance folder</span>
            <input value={paths.shownMo2Instance} disabled={off} aria-label="Character MO2 instance"
                   placeholder="MO2 instance folder (optional, instead of the data folder)"
                   onChange={paths.setMo2Instance} />
          </div>
          <div className="hkx-field">
            <span className="hkx-field-label">MO2 profile</span>
            <input value={paths.mo2Profile} disabled={off} aria-label="Character MO2 profile"
                   placeholder="MO2 profile (optional)" onChange={setPath('mo2Profile')} />
          </div>
        </div>
      </details>
    </>
  );
}
