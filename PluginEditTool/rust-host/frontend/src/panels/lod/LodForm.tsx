import { CheckCircle2, Eye, Hammer, Play, Save } from 'lucide-react';
import { levelOptions, tileKey, type LodTilePlan } from './lodClient';
import type {
  LodSession, useLodBake, useLodLookups, useLodScopedGenerate, useLodVerify,
} from './useLodActions';
import type { useLodInputs } from './useLodState';

type Flags = LodSession['flags'];

function tileClass(tile: LodTilePlan, selected: string): string {
  const parts = ['lod-tile'];
  if (tile.rebuild) parts.push('rebuild');
  if (selected === tileKey(tile)) parts.push('selected');
  return parts.join(' ');
}

export function LodInputFields({ inputs, busy }: { inputs: ReturnType<typeof useLodInputs>; busy: boolean }) {
  return (
    <>
      <label className="lod-field">
        <span>Plugins (one path per line, load order)</span>
        <textarea value={inputs.pluginPaths} disabled={busy}
                  onChange={e => inputs.setPluginPaths(e.target.value)}
                  placeholder={'C:\\MO2\\mods\\...\\Fallout4.esm'} />
      </label>
      <label className="lod-field">
        <span>Data folder</span>
        <input value={inputs.dataDir} disabled={busy}
               onChange={e => inputs.changeDataDir(e.target.value)}
               placeholder="C:\Games\Fallout 4\Data" />
      </label>
      <label className="lod-field">
        <span>Archives (one path per line, optional)</span>
        <textarea value={inputs.archivePaths} disabled={busy}
                  onChange={e => inputs.setArchivePaths(e.target.value)}
                  placeholder="Fallout4 - Meshes.ba2" />
      </label>
    </>
  );
}

export function LodWorldFields({ worlds: state, results, busy }: {
  worlds: LodSession['worlds'];
  results: LodSession['results'];
  busy: boolean;
}) {
  const { worlds, world, setWorld, level, setLevel, levels } = state;
  const { setSelected, setGeo, setCandidates } = results;
  return (
    <>
      <label className="lod-field">
        <span>Worldspace</span>
        <select value={world} disabled={busy || worlds.length === 0}
                onChange={e => {
                  setWorld(e.target.value);
                  const next = worlds.find(w => w.name === e.target.value) ?? null;
                  const options = levelOptions(next);
                  setLevel(options.length > 0 ? options[0] : next ? next.levelMin : 4);
                  setSelected('');
                  setGeo(null);
                  setCandidates(null);
                }}>
          {worlds.length === 0 ? <option value="">Load worlds first…</option> : null}
          {worlds.map(w => <option key={w.name} value={w.name}>{w.name}</option>)}
        </select>
      </label>
      <label className="lod-field">
        <span>Level</span>
        <select value={level} disabled={busy || levels.length === 0}
                onChange={e => {
                  setLevel(Number(e.target.value));
                  setSelected('');
                  setGeo(null);
                  setCandidates(null);
                }}>
          {levels.map(l => <option key={l} value={l}>{l}</option>)}
        </select>
      </label>
    </>
  );
}

export function LodPlanActions({ flags, lookups, bake }: {
  flags: Flags;
  lookups: ReturnType<typeof useLodLookups>;
  bake: ReturnType<typeof useLodBake>;
}) {
  return (
    <div className="lod-action-group">
      <span className="lod-action-label">Plan &amp; Inspect</span>
      <div className="lod-actions">
        <button className="sidebar-action-btn" onClick={lookups.makePlan} disabled={!flags.canPlan}>
          <Play size={13} /> Plan rebakes
        </button>
        <button className="sidebar-action-btn" onClick={lookups.preview} disabled={!flags.canPreview}>
          <Eye size={13} /> Preview tile
        </button>
        <button className="sidebar-action-btn" onClick={lookups.listObjectCandidates} disabled={!flags.canCandidates}
                title="List the references that may enter object LOD for this world and level, with a count per skip reason.">
          Candidates
        </button>
        <button className="sidebar-action-btn" onClick={() => bake.generate(false)} disabled={!flags.canDryRun}
                title="Report what a bake would write, without changing any file.">
          Dry run
        </button>
      </div>
    </div>
  );
}

export function LodGenerateActions({ flags, world, level, bake }: {
  flags: Flags;
  world: string;
  level: number;
  bake: ReturnType<typeof useLodBake> & ReturnType<typeof useLodScopedGenerate>;
}) {
  return (
    <div className="lod-action-group">
      <span className="lod-action-label">Generate</span>
      <div className="lod-actions">
        <button className="sidebar-action-btn" onClick={() => bake.generate(true)}
                disabled={!flags.canWrite}
                title={
                  'Write every tile that needs a rebake, in every worldspace and level, ' +
                  'then keep only the ledger the writer committed.'
                }>
          <Hammer size={13} /> Generate tiles
        </button>
        <button className="sidebar-action-btn" onClick={bake.generateForWorld}
                disabled={!flags.canWriteWorld}
                title={`Write only the tiles of ${world || 'the selected worldspace'} that need a rebake.`}>
          <Hammer size={13} /> Generate world
        </button>
        <button className="sidebar-action-btn" onClick={bake.generateLevel}
                disabled={!flags.canWriteWorld}
                title={`Write only level ${level} of ${world || 'the selected worldspace'} that needs a rebake.`}>
          <Hammer size={13} /> Generate level
        </button>
        {bake.scopedRunning && (
          <button className="sidebar-action-btn" onClick={bake.cancel} title="Stop the running bake after the tile in flight.">
            Cancel
          </button>
        )}
        <button className="sidebar-action-btn" onClick={bake.record} disabled={!flags.canCommit}
                title="Only after the planned tiles were written: merge them into the ledger.">
          <Save size={13} /> Record baked tiles
        </button>
      </div>
    </div>
  );
}

export function LodVerifyActions({ flags, world, judge }: {
  flags: Flags;
  world: string;
  judge: ReturnType<typeof useLodVerify>;
}) {
  return (
    <div className="lod-action-group">
      <span className="lod-action-label">Verify</span>
      <div className="lod-actions">
        <button className="sidebar-action-btn" onClick={() => judge('')} disabled={!flags.canVerify}
                title="Judge every tile and atlas map on disk against the stored ledger.">
          <CheckCircle2 size={13} /> Verify tiles
        </button>
        <button className="sidebar-action-btn" onClick={() => judge(world)}
                disabled={!flags.canVerify || world.length === 0}
                title="Judge the selected worldspace's tiles and atlas maps on disk against the stored ledger.">
          <CheckCircle2 size={13} /> Verify world
        </button>
      </div>
    </div>
  );
}

export function LodTileList({ tiles, selected, onSelect }: {
  tiles: LodTilePlan[];
  selected: string;
  onSelect: (key: string) => void;
}) {
  return (
    <div className="lod-tiles" aria-label="Planned tiles">
      {tiles.length === 0 ? (
        <div className="lod-empty">No tiles planned for this world and level.</div>
      ) : tiles.map(tile => (
        <button key={tileKey(tile)}
                className={tileClass(tile, selected)}
                onClick={() => onSelect(tileKey(tile))}
                title={`${tile.inputs} input placement(s)`}>
          <span>{tile.kind}</span>
          <span>x {tile.x}</span>
          <span>y {tile.y}</span>
          <span>{tile.rebuild ? 'rebake' : 'current'}</span>
        </button>
      ))}
    </div>
  );
}
