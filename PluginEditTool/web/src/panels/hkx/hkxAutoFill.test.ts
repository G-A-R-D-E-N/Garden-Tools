import { describe, expect, it, vi } from 'vitest';
import type { HkxHost } from '../../core/backend';
import { autoFillFromHkxFile, detectHkxKindFromClasses } from './hkxAutoFill';

describe('HKX auto-fill on file open', () => {
  it('detects HKX kind from InspectObjects classes and falls back to filename heuristics', () => {
    expect(detectHkxKindFromClasses(['hkaSplineCompressedAnimation'], 'foo.hkx')).toBe('animation');
    expect(detectHkxKindFromClasses(['hkaSkeleton'], 'foo.hkx')).toBe('skeleton');
    expect(detectHkxKindFromClasses(['hkpRigidBody', 'hkaSkeleton'], 'foo.hkx')).toBe('ragdoll');
    expect(detectHkxKindFromClasses(['hkbBehaviorGraph'], 'foo.hkx')).toBe('behavior');
    expect(detectHkxKindFromClasses(['hkbProjectData'], 'foo.hkx')).toBe('project');
    expect(detectHkxKindFromClasses(['hkaAnimationContainer', 'hkaSkeleton'], 'skeleton.hkx')).toBe('skeleton');
    expect(detectHkxKindFromClasses(['hkaAnimationContainer', 'hkpRigidBody'], 'ragdoll.hkx')).toBe('ragdoll');
    expect(detectHkxKindFromClasses([], 'D:\\Data\\Meshes\\Actors\\Character\\CharacterAssets\\skeleton.hkx')).toBe('skeleton');
    expect(detectHkxKindFromClasses([], 'D:\\Data\\Meshes\\Actors\\Character\\Animations\\Idle.hkx')).toBe('animation');
  });

  it('auto-fills skeleton, ragdoll, project, and body mesh when opening an animation HKX', async () => {
    const host: HkxHost = {
      Skeleton: vi.fn(),
      LoadClip: vi.fn(),
      Pose: vi.fn(),
      PoseBoth: vi.fn(),
      InspectAnimation: vi.fn(),
      InspectObjects: vi.fn(async () => JSON.stringify({
        object_count: 2,
        matched: 2,
        classes: ['hkaSplineCompressedAnimation'],
        objects: [],
        diagnostics: [],
      })),
      ProjectChain: vi.fn(async () => JSON.stringify({
        root: 'D:\\Data\\Meshes\\Actors\\Character\\Animations\\MT\\Idle.hkx',
        links: [
          { role: 'skeleton', declared: 'skeleton.hkx', resolved: 'D:\\Data\\Meshes\\Actors\\Character\\CharacterAssets\\skeleton.hkx', source: 'loose', exists: true, blocked: false, note: '' },
          { role: 'ragdoll', declared: 'ragdoll.hkx', resolved: 'D:\\Data\\Meshes\\Actors\\Character\\CharacterAssets\\ragdoll.hkx', source: 'loose', exists: true, blocked: false, note: '' },
          { role: 'project', declared: 'DefaultMale.hkx', resolved: 'D:\\Data\\Meshes\\Actors\\Character\\DefaultMale.hkx', source: 'loose', exists: true, blocked: false, note: '' },
        ],
        animations: [],
        problems: [],
        warnings: [],
        ok: true,
        notes: [],
      })),
      AnimationIndex: vi.fn(async () => JSON.stringify({
        manager: 'vanilla',
        profile: '',
        data_folder: 'D:\\Data',
        sources: [],
        notes: [],
        total: 1,
        counts: { animation: 1 },
        matched: 1,
        offset: 0,
        limit: 25,
        truncated: false,
        entries: [],
        facets: { projects: { values: [], hidden: 0 }, races: { values: [], hidden: 0 }, characters: { values: [], hidden: 0 } },
        actor: {
          actor_root: 'meshes\\actors\\character',
          skeleton: 'meshes\\actors\\character\\characterassets\\skeleton.hkx',
          skeleton_provider: { label: 'Data', origin: 'loose', source: 'D:\\Data', file: '' },
          skeleton_candidates: [],
          skeleton_nif: 'meshes\\actors\\character\\characterassets\\skeleton.nif',
          skeleton_nif_provider: { label: 'Data', origin: 'loose', source: 'D:\\Data', file: '' },
          body: 'meshes\\actors\\character\\characterassets\\malebody.nif',
          body_provider: {
            label: 'Data',
            origin: 'loose',
            source: 'D:\\Data',
            file: 'D:\\Data\\meshes\\actors\\character\\characterassets\\malebody.nif',
          },
          body_candidates: [],
          body_candidate_total: 1,
          notes: [],
        },
      })),
    };

    const res = await autoFillFromHkxFile(
      host,
      'D:\\Data\\Meshes\\Actors\\Character\\Animations\\MT\\Idle.hkx',
      { dataFolder: 'D:\\Data', currentSkeleton: 'D:\\Data\\Meshes\\Actors\\Deathclaw\\skeleton.hkx' },
    );

    expect(res.kind).toBe('animation');
    expect(res.animationPath).toBe('D:\\Data\\Meshes\\Actors\\Character\\Animations\\MT\\Idle.hkx');
    expect(res.skeletonPath).toBe('D:\\Data\\Meshes\\Actors\\Character\\CharacterAssets\\skeleton.hkx');
    expect(res.ragdollPath).toBe('D:\\Data\\Meshes\\Actors\\Character\\CharacterAssets\\ragdoll.hkx');
    expect(res.projectPath).toBe('D:\\Data\\Meshes\\Actors\\Character\\DefaultMale.hkx');
    expect(res.bodyNifPath).toBe('D:\\Data\\meshes\\actors\\character\\characterassets\\malebody.nif');
    expect(res.filledFields).toEqual(expect.arrayContaining(['Skeleton', 'Animation', 'Ragdoll', 'Project', 'Body mesh']));
  });
});
