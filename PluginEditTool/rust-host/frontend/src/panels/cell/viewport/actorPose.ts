import type { CellPlacedReference, HkxBone, HkxHost } from '../../../core/backend';
import { errorText } from '../../../core/errors';
import { poseShape } from '../../../util/skinPose';
import { extractAnimationAsset, type HkxIndexSources } from '../../hkx/animation/hkxAnimationIndexClient';
import { parsed } from '../../hkx/hkxParse';
import '../../hkx/hkxHost';
import type { NifGeo, NifShapeGeo } from '../../nif/nifGeo';
import type { CellGeoMap } from './cellGeometry';
import { posedModelPath } from './posedPath';

export type ActorPoses = Map<string, HkxBone[] | { error: string }>;

const POSE_TIME_SECONDS = 0;

export const actorPoseKeyOf = (ref: Pick<CellPlacedReference, 'actorPose'>): string | null =>
  ref.actorPose?.skeleton && ref.actorPose.idle ? `${ref.actorPose.skeleton}|${ref.actorPose.idle}` : null;

export function wantedActorPoseKeys(refs: readonly CellPlacedReference[]): string[] {
  const keys = new Set<string>();
  for (const ref of refs) {
    const key = actorPoseKeyOf(ref);
    if (key && ref.actorParts?.length) keys.add(key);
  }
  return Array.from(keys).sort();
}

export async function readGameSources(): Promise<HkxIndexSources | null> {
  const host = window.chrome?.webview?.hostObjects?.settings;
  if (!host?.GetSettings) return null;
  try {
    const raw: unknown = await host.GetSettings();
    const settings = (typeof raw === 'string' ? JSON.parse(raw) : raw) as { DataFolder?: string; Mo2InstancePath?: string };
    return { dataFolder: (settings.DataFolder ?? '').trim(), mo2Folder: (settings.Mo2InstancePath ?? '').trim(), profile: '' };
  } catch {
    return null;
  }
}

// Constraint: one frame per skeleton|idle key, never per actor.
export async function fetchActorPoses(
  hkx: HkxHost | undefined,
  sources: HkxIndexSources | null,
  keys: readonly string[],
): Promise<ActorPoses> {
  const poses: ActorPoses = new Map();
  for (const key of keys) {
    try {
      if (!hkx) throw new Error('the animation host is not connected');
      if (!sources || (!sources.dataFolder && !sources.mo2Folder)) throw new Error('no game Data folder or MO2 instance is set in Settings');
      const [skeleton, idle] = key.split('|');
      const [skeletonFile, idleFile] = await Promise.all([
        extractAnimationAsset(hkx, sources, skeleton),
        extractAnimationAsset(hkx, sources, idle),
      ]);
      const pose = parsed<{ bones?: HkxBone[]; error?: string }>(
        await hkx.Pose(skeletonFile.path, idleFile.path, POSE_TIME_SECONDS, 'model'));
      if (!pose.bones?.length) throw new Error('the idle clip posed no bones');
      poses.set(key, pose.bones);
    } catch (e) {
      poses.set(key, { error: `idle pose unavailable (${errorText(e)})` });
    }
  }
  return poses;
}

interface PosedGeo {
  geo: NifGeo;
  unbound: string | null;
}

const posedCache = new WeakMap<NifGeo, WeakMap<HkxBone[], PosedGeo>>();

function posedGeo(geo: NifGeo, bones: HkxBone[]): PosedGeo {
  const byBones = posedCache.get(geo) ?? new WeakMap<HkxBone[], PosedGeo>();
  posedCache.set(geo, byBones);
  const hit = byBones.get(bones);
  if (hit) return hit;
  let unbound: string | null = null;
  const shapes = geo.shapes.map((shape): NifShapeGeo => {
    if (!shape.skin?.bones.length) {
      if (shape.skinned && !unbound) unbound = `${shape.name} has no skin data`;
      return shape;
    }
    const posed = poseShape(shape.verts, shape.normals, shape.skin, bones);
    if (posed.unmatched >= shape.skin.bones.length) {
      if (!unbound) unbound = `${shape.name} matches no bone of the skeleton`;
      return shape;
    }
    return { ...shape, verts: posed.positions, normals: posed.normals.length > 0 ? posed.normals : shape.normals };
  });
  const result = { geo: { ...geo, shapes }, unbound };
  byBones.set(bones, result);
  return result;
}

export interface ActorScene {
  references: CellPlacedReference[];
  geometry: CellGeoMap;
  reasons: string[];
}

const rewrittenRefs = new WeakMap<CellPlacedReference, { key: string; ref: CellPlacedReference }>();

// Constraint: an actor is posed whole or not at all.
export function applyActorPoses(refs: CellPlacedReference[], geometry: CellGeoMap, poses: ActorPoses): ActorScene {
  const posedEntries: CellGeoMap = {};
  const reasons = new Set<string>();
  let posedAny = false;
  const references = refs.map(ref => {
    const parts = ref.actorParts;
    if (!parts?.length) return ref;
    const key = actorPoseKeyOf(ref);
    if (!key) {
      reasons.add(ref.actorPose?.reason || 'no idle pose source');
      return ref;
    }
    const pose = poses.get(key);
    if (!pose) return ref;
    if (!Array.isArray(pose)) {
      reasons.add(pose.error);
      return ref;
    }
    const posed = parts.map(part => {
      const geo = geometry[part];
      return geo && 'shapes' in geo ? posedGeo(geo, pose) : null;
    });
    const unbound = posed.find(entry => entry?.unbound)?.unbound;
    if (unbound) {
      reasons.add(unbound);
      return ref;
    }
    parts.forEach((part, i) => {
      const entry = posed[i]?.geo ?? geometry[part];
      if (entry) posedEntries[posedModelPath(part, key)] = entry;
    });
    posedAny = true;
    let cached = rewrittenRefs.get(ref);
    if (!cached || cached.key !== key) {
      cached = { key, ref: { ...ref, actorParts: parts.map(part => posedModelPath(part, key)) } };
      rewrittenRefs.set(ref, cached);
    }
    return cached.ref;
  });
  return {
    references: posedAny ? references : refs,
    geometry: posedAny ? { ...geometry, ...posedEntries } : geometry,
    reasons: Array.from(reasons),
  };
}
