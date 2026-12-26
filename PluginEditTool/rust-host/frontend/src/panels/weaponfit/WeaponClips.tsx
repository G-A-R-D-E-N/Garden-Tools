import { useState } from 'react';
import type { WeaponSession } from './useWeaponFit';
import {
  assetClip, matchingSets, uniqueClips, type ClipCheck, type ClipFrame, type ClipSet, type ClipSourceFields,
} from './weaponModel';

const SEARCH_FIELDS: [keyof ClipSourceFields, string][] = [
  ['dataFolder', 'Game Data folder'],
  ['mo2Instance', 'MO2 instance (optional)'],
  ['profile', 'MO2 profile (optional)'],
  ['plugin', 'Plugin with the weapon record'],
  ['editorId', 'Vanilla weapon editor ID'],
];

const setLabel = (set: ClipSet) =>
  [set.race, set.graph, ...set.actor_keywords, ...set.target_keywords].filter(Boolean).join(' / ');

function ClipChoice({ label, value, sets, onChange }: {
  label: string;
  value: string;
  sets: ClipSet[];
  onChange: (next: string) => void;
}) {
  const listed = uniqueClips(sets).some(clip => assetClip(clip.path) === value);
  return (
    <label className="papyrus-field">
      <span>{label}</span>
      <select className="nif-in" aria-label={label} value={listed ? value : ''} onChange={e => onChange(e.target.value)}>
        <option value="">Typed path or none</option>
        {sets.map((set, index) => (
          <optgroup key={index} label={setLabel(set)}>
            {set.clips.map(clip => <option key={clip.path} value={assetClip(clip.path)}>{clip.path}</option>)}
          </optgroup>
        ))}
      </select>
    </label>
  );
}

export function ClipFinder({ session }: { session: WeaponSession }) {
  const { search, findClips, setSourceField, chooseClip, paths, unavailable } = session;
  const [filter, setFilter] = useState('');
  const { fields, found, searching, error } = search;
  const sets = matchingSets(found?.sets ?? [], filter);
  return (
    <fieldset className="weapon-group">
      <legend>Animations from game data</legend>
      {SEARCH_FIELDS.map(([key, label]) => (
        <label className="papyrus-field" key={key}>
          <span>{label}</span>
          <input className="nif-in" value={fields[key]} aria-label={label} onChange={e => setSourceField(key, e.target.value)} />
        </label>
      ))}
      <button type="button" className="sidebar-action-btn" onClick={() => void findClips()}
              disabled={unavailable || searching || !fields.plugin.trim() || !fields.editorId.trim()}>
        {searching ? 'Searching...' : 'Find animations'}
      </button>
      {error && <div className="weapon-error" role="alert">{error}</div>}
      {found && (
        <>
          <div className="weapon-busy">
            {uniqueClips(found.sets).length} clips for keywords {found.keywords.join(', ') || '(none)'}
          </div>
          <label className="papyrus-field">
            <span>Filter clips by path</span>
            <input className="nif-in" value={filter} aria-label="Filter clips by path" onChange={e => setFilter(e.target.value)} />
          </label>
          <ClipChoice label="Animation clip" value={paths.animation} sets={sets}
                      onChange={value => chooseClip('animation', value)} />
          <ClipChoice label="Base pose clip" value={paths.baseClip} sets={sets}
                      onChange={value => chooseClip('baseClip', value)} />
          <ListedClips session={session} sets={sets} />
          {!!found.notes.length && (
            <ul className="weapon-notes">
              {found.notes.map(note => <li key={note} className="weapon-warning">{note}</li>)}
            </ul>
          )}
        </>
      )}
    </fieldset>
  );
}

function ListedClips({ session, sets }: { session: WeaponSession; sets: ClipSet[] }) {
  const { tab, scene, busy, checkAllClips } = session;
  const clips = uniqueClips(sets);
  if (tab !== 'fit') return null;
  return (
    <button type="button" className="sidebar-action-btn" disabled={!scene || !!busy || !clips.length}
            onClick={() => checkAllClips(clips)}>
      Check clipping in {clips.length} listed clips
    </button>
  );
}

const worstDepth = (row: ClipCheck) => Math.max(row.worstBody?.body_depth ?? 0, row.worstParts?.part_depth ?? 0);

export function ClipBatch({ session }: { session: WeaponSession }) {
  const { batch, chooseClip, update, setPlaying } = session;
  const { results, progress, cancel } = batch;
  if (!results) return null;
  const flagged = results
    .filter(row => row.error || row.worstBody || row.worstParts)
    .sort((a, b) => worstDepth(b) - worstDepth(a));
  const warnings = [...new Set(results.flatMap(row => row.warnings))];
  const unchecked = results.filter(row => !row.error && !row.bodyChecked).length;
  const show = (row: ClipCheck, frame: ClipFrame) => {
    setPlaying(false);
    chooseClip('animation', assetClip(row.clip.path));
    update({ time: frame.time });
  };
  return (
    <div data-testid="weapon-batch">
      {progress && <button type="button" className="nif-mini-btn" onClick={cancel}>Cancel batch</button>}
      <div className="weapon-busy">
        {results.length} clips checked: {results.filter(row => row.worstBody).length} with body overlap,{' '}
        {results.filter(row => row.worstParts).length} with parts overlap, {results.filter(row => row.error).length} failed
        {unchecked > 0 && `, body not checked in ${unchecked}`}
      </div>
      <ul className="weapon-notes">
        {flagged.map(row => (
          <li key={row.clip.path} title={row.clip.path}>
            {row.clip.name}
            {row.error && <span className="weapon-warning">: {row.error}</span>}
            {row.worstBody && (
              <button type="button" className="weapon-link" onClick={() => show(row, row.worstBody!)}>
                : body overlap in {row.framesWithBody} of {row.frames} frames, depth {row.worstBody.body_depth.toFixed(2)}
              </button>
            )}
            {row.worstParts && (
              <button type="button" className="weapon-link" onClick={() => show(row, row.worstParts!)}>
                : {row.worstParts.part_pair} overlap in {row.framesWithParts} of {row.frames} frames, depth{' '}
                {row.worstParts.part_depth.toFixed(2)}
              </button>
            )}
          </li>
        ))}
        {warnings.map(warning => <li key={warning} className="weapon-warning">{warning}</li>)}
      </ul>
    </div>
  );
}
