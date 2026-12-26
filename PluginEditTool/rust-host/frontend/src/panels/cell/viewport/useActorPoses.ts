import { useEffect, useMemo, useRef, useState } from 'react';
import { getHkx, type CellPlacedReference } from '../../../core/backend';
import { applyActorPoses, fetchActorPoses, readGameSources, wantedActorPoseKeys, type ActorPoses, type ActorScene } from './actorPose';
import type { CellGeoMap } from './cellGeometry';

const MAX_REASONS_LOGGED = 5;

// Constraint: poses live as long as the viewer, one per skeleton and idle.
export function useActorPoses(
  references: CellPlacedReference[],
  geometry: CellGeoMap,
  log?: (line: string) => void,
): ActorScene {
  const [poses, setPoses] = useState<ActorPoses>(() => new Map());
  const logRef = useRef(log);
  useEffect(() => { logRef.current = log; });
  const wanted = useMemo(() => wantedActorPoseKeys(references), [references]);

  useEffect(() => {
    const missing = wanted.filter(key => !poses.has(key));
    if (missing.length === 0) return;
    let live = true;
    void (async () => {
      const fetched = await fetchActorPoses(getHkx(), await readGameSources(), missing);
      if (!live) return;
      setPoses(prev => new Map([...prev, ...fetched]));
      const sampled = [...fetched.values()].filter(pose => Array.isArray(pose)).length;
      logRef.current?.(`• actor pose: sampled ${sampled} of ${fetched.size} idle pose(s) at frame 0`);
    })();
    return () => { live = false; };
  }, [wanted, poses]);

  const scene = useMemo(() => applyActorPoses(references, geometry, poses), [references, geometry, poses]);
  const note = scene.reasons.slice(0, MAX_REASONS_LOGGED).join('; ');
  const loggedNote = useRef('');
  useEffect(() => {
    if (note && note !== loggedNote.current) logRef.current?.(`• actors left in bind pose: ${note}`);
    loggedNote.current = note;
  }, [note]);
  return scene;
}
