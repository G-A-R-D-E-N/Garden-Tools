const KINDS = ['animation', 'behaviour', 'project', 'character', 'skeleton', 'other'];

export interface IndexFilters {
  kind: string;
  project: string;
  race: string;
  character: string;
  query: string;
}

export default function HkxAnimationIndexFilters({ filters, onChange, off }: {
  filters: IndexFilters;
  onChange: (next: IndexFilters) => void;
  off: boolean;
}) {
  const set = (key: keyof IndexFilters) => (e: { target: { value: string } }) =>
    onChange({ ...filters, [key]: e.target.value });
  return (
    <>
      <div className="hkx-field-row">
        <div className="hkx-field">
          <span className="hkx-field-label">Asset kind</span>
          <select value={filters.kind} disabled={off} aria-label="Index kind" onChange={set('kind')}>
            <option value="">any kind</option>
            {KINDS.map(k => <option key={k} value={k}>{k}</option>)}
          </select>
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Project</span>
          <input value={filters.project} disabled={off} aria-label="Index project" list="hkx-index-projects"
                 placeholder="Project" onChange={set('project')} />
        </div>
      </div>
      <div className="hkx-field-row">
        <div className="hkx-field">
          <span className="hkx-field-label">Race</span>
          <input value={filters.race} disabled={off} aria-label="Index race" list="hkx-index-races"
                 placeholder="Race" onChange={set('race')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Character</span>
          <input value={filters.character} disabled={off} aria-label="Index character" list="hkx-index-characters"
                 placeholder="Character" onChange={set('character')} />
        </div>
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Search path or provider</span>
        <input value={filters.query} disabled={off} aria-label="Index search"
               placeholder="Path or provider contains" onChange={set('query')} />
      </div>
    </>
  );
}
