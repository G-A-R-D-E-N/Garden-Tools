import { describe, expect, it, vi } from 'vitest';
import type { CellPlacedReference, HkxBone, HkxHost } from '../../../core/backend';
import type { NifGeo } from '../../nif/nifGeo';
import { groupCellReferences } from './cellSceneMeshes';
import { applyActorPoses, fetchActorPoses, wantedActorPoseKeys, type ActorPoses } from './actorPose';
import { posedModelPath, sourceModelPath } from './posedPath';

const SKELETON = 'meshes/actors/character/characterassets/skeleton.hkx';
const IDLE = 'meshes/actors/character/animations/h2h/idle.hkx';
const KEY = `${SKELETON}|${IDLE}`;
const BODY = 'meshes/actors/character/body.nif';
const HEAD = 'meshes/actors/character/head.nif';

const bone = (name: string, translation: [number, number, number]): HkxBone =>
  ({ name, parent: -1, translation, rotation: [0, 0, 0, 1], scale: [1, 1, 1] });

const skinned = (boneName: string, name = 'shape'): NifGeo => ({
  fo4: true,
  shapes: [{
    name, skinned: true, verts: [1, 2, 3], tris: [0, 0, 0], normals: [], uvs: [],
    skin: {
      weights: [1, 0, 0, 0], boneIndices: [0, 0, 0, 0],
      bones: [{ name: boneName, rotation: [1, 0, 0, 0, 1, 0, 0, 0, 1], translation: [0, 0, 0], scale: 1 }],
    },
  }],
});

const actor = (over: Partial<CellPlacedReference> = {}): CellPlacedReference => ({
  formKey: '000820:A.esp', recordType: 'ACHR', baseFormKey: '000813:A.esp', modelPath: null,
  actorParts: [BODY, HEAD], actorPose: { skeleton: SKELETON, idle: IDLE, reason: '' },
  position: { x: 0, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 }, scale: 1, ...over,
} as CellPlacedReference);

const posed = (bones: HkxBone[]): ActorPoses => new Map([[KEY, bones]]);

describe('actor idle pose', () => {
  it('skins every part of an actor with the idle pose and draws it from posed geometry keys', () => {
    // Constraint: detects an actor left in bind pose after its idle pose loaded, or a posed key the scene cannot find.
    const geometry = { [BODY]: skinned('Hip', 'body'), [HEAD]: skinned('Hip', 'head') };
    const scene = applyActorPoses([actor()], geometry, posed([bone('Hip', [10, 0, 0])]));
    expect(scene.reasons).toEqual([]);
    expect(scene.references[0].actorParts).toEqual([posedModelPath(BODY, KEY), posedModelPath(HEAD, KEY)]);
    const body = scene.geometry[posedModelPath(BODY, KEY)] as NifGeo;
    expect(body.shapes[0].verts).toEqual([11, 2, 3]);
    expect((geometry[BODY] as NifGeo).shapes[0].verts).toEqual([1, 2, 3]);
    const grouped = groupCellReferences(scene.references, scene.geometry);
    expect(grouped.placeholders).toEqual([]);
    expect([...grouped.byScolModel.keys()]).toEqual([posedModelPath(BODY, KEY), posedModelPath(HEAD, KEY)]);
  });

  it('keeps the actor in bind pose, with the reason, when its pose did not load', () => {
    // Constraint: detects a failed pose hiding the actor, or the fallback leaving no reason for the log.
    const geometry = { [BODY]: skinned('Hip') };
    const original = actor({ actorParts: [BODY] });
    const failed: ActorPoses = new Map([[KEY, { error: 'idle pose unavailable (no Data folder)' }]]);
    const scene = applyActorPoses([original], geometry, failed);
    expect(scene.references[0]).toBe(original);
    expect(scene.geometry).toBe(geometry);
    expect(scene.reasons).toEqual(['idle pose unavailable (no Data folder)']);
  });

  it('keeps the actor in bind pose with the native reason when the race has no idle', () => {
    // Constraint: detects an actor without a skeleton or idle being posed, or its native reason being dropped.
    const noIdle = actor({ actorPose: { skeleton: SKELETON, idle: null, reason: 'no idle mapped for race SuperMutantRace' } });
    const scene = applyActorPoses([noIdle], { [BODY]: skinned('Hip') }, new Map());
    expect(scene.references[0]).toBe(noIdle);
    expect(scene.reasons).toEqual(['no idle mapped for race SuperMutantRace']);
    expect(wantedActorPoseKeys([noIdle])).toEqual([]);
  });

  it('poses an actor whole or not at all when one part matches no bone', () => {
    // Constraint: detects a posed body drawn next to a bind-pose head.
    const geometry = { [BODY]: skinned('Hip'), [HEAD]: skinned('Antler', 'head') };
    const scene = applyActorPoses([actor()], geometry, posed([bone('Hip', [10, 0, 0])]));
    expect(scene.references[0].actorParts).toEqual([BODY, HEAD]);
    expect(Object.keys(scene.geometry)).toEqual([BODY, HEAD]);
    expect(scene.reasons).toEqual(['head matches no bone of the skeleton']);
  });

  it('shares one posed geometry between actors of the same pose and keeps the object stable', () => {
    // Constraint: detects re-skinning a mesh for every actor, which breaks instancing and the geometry cache.
    const geometry = { [BODY]: skinned('Hip') };
    const bones = [bone('Hip', [10, 0, 0])];
    const first = actor({ formKey: '000820:A.esp', actorParts: [BODY] });
    const second = actor({ formKey: '000821:A.esp', actorParts: [BODY] });
    const a = applyActorPoses([first, second], geometry, posed(bones));
    const b = applyActorPoses([first, second], geometry, posed(bones));
    expect(a.geometry[posedModelPath(BODY, KEY)]).toBe(b.geometry[posedModelPath(BODY, KEY)]);
    expect(a.references[0]).toBe(b.references[0]);
    expect(wantedActorPoseKeys([first, second])).toEqual([KEY]);
  });

  it('leaves a part whose geometry has not arrived out of the posed set and keeps failed parts failed', () => {
    // Constraint: detects an actor boxed while one mesh streams in, or a failed mesh drawn as if it loaded.
    const geometry = { [BODY]: skinned('Hip'), [HEAD]: { error: 'missing' } };
    const scene = applyActorPoses([actor({ actorParts: [BODY, HEAD, 'meshes/outfit.nif'] })], geometry, posed([bone('Hip', [1, 0, 0])]));
    expect(scene.geometry[posedModelPath(HEAD, KEY)]).toEqual({ error: 'missing' });
    expect(posedModelPath('meshes/outfit.nif', KEY) in scene.geometry).toBe(false);
  });

  it('strips the pose suffix so textures resolve against the source mesh', () => {
    // Constraint: detects a posed key sent to the texture resolver, which would leave posed actors untextured.
    expect(sourceModelPath(posedModelPath(BODY, KEY))).toBe(BODY);
    expect(sourceModelPath(BODY)).toBe(BODY);
  });
});

describe('fetchActorPoses', () => {
  const sources = { dataFolder: 'C:/Data', mo2Folder: '', profile: '' };
  const host = (pose: () => Promise<unknown>) => ({
    ExtractAnimationAsset: vi.fn(async (_d: string, _m: string, _p: string, path: string) => JSON.stringify({ path: `C:/tmp/${path.split('/').pop()}` })),
    Pose: vi.fn(pose),
  }) as unknown as HkxHost;

  it('extracts the skeleton and the idle once per key and samples frame zero in model space', async () => {
    // Constraint: detects sampling per actor instead of per race, or a pose taken in local space.
    const hkx = host(async () => JSON.stringify({ bones: [bone('Hip', [1, 2, 3])] }));
    const poses = await fetchActorPoses(hkx, sources, [KEY]);
    expect(poses.get(KEY)).toEqual([bone('Hip', [1, 2, 3])]);
    expect(hkx.Pose).toHaveBeenCalledTimes(1);
    expect(hkx.Pose).toHaveBeenCalledWith('C:/tmp/skeleton.hkx', 'C:/tmp/idle.hkx', 0, 'model');
  });

  it('reports a reason instead of throwing when the host, the game folder or the clip is missing', async () => {
    // Constraint: detects a missing host or an unreadable clip taking the whole cell down instead of leaving bind pose.
    expect((await fetchActorPoses(undefined, sources, [KEY])).get(KEY)).toEqual({ error: expect.stringContaining('animation host') });
    const unset = await fetchActorPoses(host(async () => '{}'), { dataFolder: '', mo2Folder: '', profile: '' }, [KEY]);
    expect(unset.get(KEY)).toEqual({ error: expect.stringContaining('Settings') });
    const broken = await fetchActorPoses(host(async () => JSON.stringify({ error: 'bad clip' })), sources, [KEY]);
    expect(broken.get(KEY)).toEqual({ error: expect.stringContaining('bad clip') });
    const empty = await fetchActorPoses(host(async () => JSON.stringify({ bones: [] })), sources, [KEY]);
    expect(empty.get(KEY)).toEqual({ error: expect.stringContaining('no bones') });
  });
});
