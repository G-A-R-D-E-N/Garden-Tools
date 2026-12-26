import { useMemo } from 'react';
import { Mountain, X, CheckCircle2, XCircle, ListChecks } from 'lucide-react';
import { getLod, getNif } from '../../core/backend';
import { describeProgress, describeScopedProgress, tilesFor } from './lodClient';
import { lodFlags } from './lodFlags';
import {
  LodGenerateActions, LodInputFields, LodPlanActions, LodTileList, LodVerifyActions, LodWorldFields,
} from './LodForm';
import { LodCandidateSkips, LodGenerateViews, LodLog, LodVerifyRows, LodViewport } from './LodOutput';
import { useLodBake, useLodLookups, useLodScopedGenerate, useLodVerify } from './useLodActions';
import { useLodInputs, useLodResults, useLodRunner, useLodWorlds } from './useLodState';
import './LodPanel.css';

export default function LodPanel({ onClose }: { onClose: () => void }) {
  const results = useLodResults();
  const inputs = useLodInputs(results.clear);
  const worlds = useLodWorlds();
  const runner = useLodRunner();
  const lod = getLod();
  const nif = getNif();
  const unavailable = !lod;

  const { plan, report, verify, candidates, selected, setSelected, geo, previewPath } = results;
  const { pluginPaths, dataDir } = inputs;
  const { world, level } = worlds;
  const { busy, banner, log } = runner;

  const tiles = useMemo(() => tilesFor(plan, world, level), [plan, world, level]);
  const needing = tiles.filter(tile => tile.rebuild).length;
  const flags = lodFlags({ unavailable, busy, pluginPaths, dataDir, world, level, selected, plan });

  const session = { lod, nif, inputs, results, worlds, runner, flags, tiles };
  const lookups = useLodLookups(session);
  const bake = useLodBake(session);
  const scopedBake = useLodScopedGenerate(session);
  const judge = useLodVerify(session);
  const { scoped } = scopedBake;

  return (
    <div className="lod-overlay" onClick={onClose}>
      <div className="lod-modal glass-panel" onClick={e => e.stopPropagation()}>
        <div className="lod-header">
          <span className="lod-title"><Mountain size={16} /> LODGen</span>
          <button className="lod-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {unavailable && (
          <div className="lod-warn">LOD bridge not available -- run the desktop app (not the browser dev server).</div>
        )}

        <div className="lod-body">
          <div className="lod-form">
            <LodInputFields inputs={inputs} busy={busy} />

            <div className="lod-actions">
              <button className="sidebar-action-btn" onClick={lookups.load}
                      disabled={unavailable || busy || !pluginPaths.trim()}>
                Load worlds
              </button>
            </div>

            <LodWorldFields worlds={worlds} results={results} busy={busy} />

            <div className="lod-action-groups">
              <LodPlanActions flags={flags} lookups={lookups} bake={bake} />
              <LodGenerateActions flags={flags} world={world} level={level} bake={{ ...bake, ...scopedBake }} />
              <LodVerifyActions flags={flags} world={world} judge={judge} />
            </div>

            <LodTileList tiles={tiles} selected={selected} onSelect={setSelected} />
          </div>

          <div className="lod-output">
            {banner && (
              <div className={`lod-banner ${banner.kind}`}>
                {banner.kind === 'ok' ? <CheckCircle2 size={14} /> : <XCircle size={14} />}
                <span>{banner.text}</span>
              </div>
            )}
            <div className="lod-progress">
              <ListChecks size={13} /> {describeProgress(tiles.length, needing)}
            </div>
            {scoped && (
              <div className="lod-progress" aria-label="Scoped progress">
                <ListChecks size={13} /> {describeScopedProgress(scoped)}
              </div>
            )}
            {report && <LodGenerateViews report={report} />}
            {verify && <LodVerifyRows verify={verify} />}
            {candidates && candidates.skipped.length > 0 && <LodCandidateSkips candidates={candidates} />}
            <LodViewport geo={geo} />
            {previewPath && <span className="lod-preview-path">{previewPath}</span>}
            <LodLog log={log} />
          </div>
        </div>
      </div>
    </div>
  );
}
