import { useState } from 'react';
import type { HkxAnimationActor } from './hkxAnimationIndexClient';
import { useActorBodies, type ActorBodyRace, type OpenAsset } from './useAnimationIndex';

interface Props {
  actor: HkxAnimationActor;
  off: boolean;
  onOpen: OpenAsset;
  onPickSkeleton: (path: string) => void;
  onShowBody?: (nifPath: string) => void;
}

function ActorSkeleton({ actor, off, onOpen, onPickSkeleton }: Props) {
  return (
    <>
      <div className="hkx-status">
        Skeleton: {actor.skeleton ?? 'none chosen'}
        {actor.skeleton_provider ? ` (from ${actor.skeleton_provider.label})` : ''}
        {actor.skeleton ? (
          <button className="sidebar-action-btn" disabled={off}
                  onClick={() => void onOpen(actor.skeleton_provider, actor.skeleton!, onPickSkeleton)}>
            Use matched skeleton
          </button>
        ) : null}
      </div>
      {actor.skeleton_nif ? (
        <div className="hkx-status">Skeleton model: {actor.skeleton_nif}
          {actor.skeleton_nif_provider ? ` (from ${actor.skeleton_nif_provider.label})` : ''}</div>
      ) : null}
      {!actor.skeleton && actor.skeleton_candidates.length > 0 ? (
        <ul className="hkx-list" role="list" aria-label="Skeleton candidates">
          {actor.skeleton_candidates.map(candidate => <li key={candidate}>{candidate}</li>)}
        </ul>
      ) : null}
    </>
  );
}

function ActorBody({ actor, off, onOpen, onShowBody }: Props) {
  return (
    <>
      <div className="hkx-status">
        Body: {actor.body ?? 'none chosen'}
        {actor.body_provider ? ` (from ${actor.body_provider.label})` : ''}
        {actor.body && onShowBody ? (
          <button className="sidebar-action-btn" disabled={off} aria-label={`Show body ${actor.body}`}
                  onClick={() => void onOpen(actor.body_provider, actor.body!, onShowBody)}>
            Show body
          </button>
        ) : null}
      </div>
      {!actor.body && actor.body_candidates.length > 0 ? (
        <ul className="hkx-list" role="list" aria-label="Body candidates">
          {actor.body_candidates.map(candidate => (
            <li key={candidate}>{candidate}
              {onShowBody ? (
                <button className="sidebar-action-btn" disabled={off} aria-label={`Show body ${candidate}`}
                        onClick={() => void onOpen(null, candidate, onShowBody)}>
                  Show body
                </button>
              ) : null}
            </li>
          ))}
          {actor.body_candidate_total > actor.body_candidates.length ? (
            <li>{actor.body_candidate_total - actor.body_candidates.length} more not listed</li>
          ) : null}
        </ul>
      ) : null}
    </>
  );
}

interface RaceProps {
  races: ActorBodyRace[];
  off: boolean;
  onOpen: OpenAsset;
  onShowBody?: (nifPath: string) => void;
  onOpenFailed: () => void;
}

function HkxAnimationRaceBodies({ races, off, onOpen, onShowBody, onOpenFailed }: RaceProps) {
  return (
    <>
      <div className="hkx-status">Body: from race skin records</div>
      <ul className="hkx-list" role="list" aria-label="Race skin meshes">
        {races.flatMap(race => race.meshes.map((entry, index) => {
          const sex = entry.female ? 'female' : 'male';
          return (
            <li key={`${race.formKey}|${index}`}>
              {race.editorId} ({sex}{entry.body ? ', body' : ''}): {entry.mesh}
              {onShowBody ? (
                <button className="sidebar-action-btn" disabled={off}
                        aria-label={`Show ${race.editorId} ${sex} mesh ${entry.mesh}`}
                        onClick={() => void onOpen(null, entry.mesh, onShowBody).then(ok => { if (!ok) onOpenFailed(); })}>
                  Show body
                </button>
              ) : null}
            </li>
          );
        }))}
      </ul>
    </>
  );
}

export default function HkxAnimationActorAssets(props: Props) {
  const { actor, off, onOpen, onShowBody } = props;
  const recorded = useActorBodies(actor.actor_root);
  const [failedRoot, setFailedRoot] = useState('');
  const notes = [...new Set([...actor.notes, ...recorded.notes])];
  return (
    <div className="hkx-tool-body" aria-label="Actor assets">
      <ActorSkeleton {...props} />
      {recorded.races.length > 0 ? (
        <HkxAnimationRaceBodies races={recorded.races} off={off} onOpen={onOpen} onShowBody={onShowBody}
                                onOpenFailed={() => setFailedRoot(actor.actor_root)} />
      ) : null}
      {recorded.races.length === 0 || failedRoot === actor.actor_root ? <ActorBody {...props} /> : null}
      {notes.length > 0 ? (
        <ul className="hkx-list-warn" role="list" aria-label="Actor notes">
          {notes.map(note => <li key={note}>{note}</li>)}
        </ul>
      ) : null}
    </div>
  );
}
