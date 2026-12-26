declare module '../../core/hosts/hkx' {
  interface HkxHost {
    InspectObjects?(path: string, classPrefix?: string | null, knownLayoutOnly?: boolean | null,
                   limit?: number | null): Promise<string>;
    RootMotion?(skeletonPath: string, animationPath: string, bone: number,
                limit?: number | null): Promise<string>;
    ExtractedMotion?(animationPath: string, time?: number | null, loop?: boolean | null, includePath?: boolean | null,
                    limit?: number | null): Promise<string>;
    InspectBehavior?(path: string, limit?: number | null): Promise<string>;
    ReadBehaviorModel?(path: string, limit?: number | null): Promise<string>;
    ReadBehaviorAuthoring?(path: string): Promise<string>;
    ValidateBehaviorGraph?(path: string): Promise<string>;
    EditBehaviorGraph?(path: string, edits: string, outPath?: string | null, overwrite?: boolean | null): Promise<string>;
    ReadMappers?(path: string, recompute?: boolean | null, limit?: number | null): Promise<string>;
    ReadRagdoll?(path: string, limit?: number | null): Promise<string>;
    ReadScene?(path: string): Promise<string>;
    ProjectIndex?(root: string, query?: string | null, limit?: number | null): Promise<string>;
    SkeletonDocument?(skeletonPath: string): Promise<string>;
    SkeletonEdit?(skeletonPath: string, kind: string, bone: number, name?: string | null,
                 parent?: number | null): Promise<string>;
    SkeletonPreview?(skeletonPath: string, edits: string): Promise<string>;
    SkeletonSave?(skeletonPath: string, edits: string, outputPath?: string | null,
                 expectedHash?: string | null): Promise<string>;
    AnimationIndex?(
      dataFolder: string, mo2Folder: string, profile: string, kind: string, project: string, race: string,
      character: string, query: string, resolvePath: string, offset: number, limit: number, refresh: boolean,
    ): Promise<string>;
    ExtractAnimationAsset?(dataFolder: string, mo2Folder: string, profile: string, path: string): Promise<string>;
    ProjectChain?(hkxPath: string, dataFolder: string, mo2Folder: string, profile: string): Promise<string>;
    ProjectCheck?(hkxPath: string, dataFolder: string, mo2Folder: string, profile: string, limit: number,
                  format?: string): Promise<string>;
    SubgraphManifest?(id: string, behaviorPath: string, pathPrefixes: string[] | null, dataFolder: string,
                      mo2Folder: string, profile: string): Promise<string>;
    CharacterCheck?(skeletonPath: string, ragdollPath: string, mapperPath: string, bodyNifPath: string,
                    skeletonNifPath: string, projectHkx?: string, dataFolder?: string, mo2InstanceDir?: string,
                    mo2Profile?: string): Promise<string>;
    CharacterSavePlan?(skeletonPath: string, skeletonOutPath: string, ragdollPath: string, ragdollOutPath: string,
                       mapperPath: string, mapperOutPath: string, skinPath: string, skinOutPath: string,
                       edits?: string, overwrite?: boolean): Promise<string>;
    CharacterSave?(skeletonPath: string, skeletonOutPath: string, skeletonEdits: string, skeletonExpectedSha: string,
                   ragdollPath: string, ragdollOutPath: string, ragdollEdits: string, ragdollExpectedSha: string,
                   mapperPath: string, mapperOutPath: string, mapperEdits: string, mapperExpectedSha: string,
                   mapperIndex: number, skinPath: string, skinOutPath: string, skinEdits: string,
                   skinExpectedSha: string, overwrite: boolean): Promise<string>;
    EditMapper?(path: string, mapper: number, edits: string, outPath?: string | null, overwrite?: boolean | null,
                expectedSource?: string | null, limit?: number | null): Promise<string>;
    SaveRagdoll?(path: string, outPath: string, edits: string, overwrite?: boolean | null,
                 expectedSource?: string | null): Promise<string>;
    PreviewRagdoll?(path: string, options?: string | null): Promise<string>;
    SubgraphSweep?(dataFolder: string, mo2Folder: string, profile: string): Promise<string>;
    SubgraphDiff?(dataFolder: string, mo2Folder: string, profile: string): Promise<string>;
    CrashSubgraph?(logPath: string, text: string, dataFolder: string, mo2Folder: string, profile: string): Promise<string>;
    ModlistScan?(mode: string, dataFolder: string, mo2Folder: string, profile: string): Promise<string>;
    ClipEdit?(path: string, ops: string, outPath: string, expectedSource: string, overwrite: boolean,
              spline: boolean | null, maxPosition?: number | null, maxRotation?: number | null,
              maxScale?: number | null, skeletonPath?: string): Promise<string>;
  }
}

declare module '../../core/hosts/nif' {
  interface NifHost {
    GeoSkinned?(nifPath: string): Promise<string>;
  }
}

export {};
