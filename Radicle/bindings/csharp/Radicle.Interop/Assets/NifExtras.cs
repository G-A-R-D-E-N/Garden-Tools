using System;
using System.Collections.Generic;
using System.Numerics;
using System.Runtime.InteropServices;
using System.Text;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public enum NifConnectPointResolution
{
    Local = 0,
    Resolved = 1,
    Unresolved = 2,
    Ambiguous = 3,
}

// Invariant: Rotation is w, x, y, z; WorldPosition equals Translation when Resolution is Unresolved or Ambiguous.
public sealed record NifConnectPointInfo(
    int Block, string BlockName, string Parent, string Name, float[] Rotation, Vector3 Translation, float Scale,
    Vector3 WorldPosition, NifConnectPointResolution Resolution, bool IsCpa);

public sealed record NifConnectPointSet(IReadOnlyList<NifConnectPointInfo> Points, IReadOnlyList<string> ChildTargets, bool HasSkinnedChildren);

public static unsafe class NifConnectPoints
{
    // Invariant: covers every BSConnectPoint::Parents block (workshop CPA included) and every BSConnectPoint::Children block, in block order.
    public static NifConnectPointSet Read(ReadOnlySpan<byte> nifBytes)
    {
        if (nifBytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(nifBytes));
        IntPtr nif = IntPtr.Zero;
        fixed (byte* pointer = nifBytes)
        {
            Call.Check(RadicleNative.NifRead(pointer, (nuint)nifBytes.Length, &nif));
        }
        try
        {
            NifConnectPointList* list = null;
            Call.Check(RadicleNative.NifConnectPointsDecode(nif, &list));
            try
            {
                return ReadList(list);
            }
            finally
            {
                RadicleNative.NifConnectPointsFree(list);
            }
        }
        finally
        {
            RadicleNative.NifDestroy(nif);
        }
    }

    private static NifConnectPointSet ReadList(NifConnectPointList* list)
    {
        var points = new NifConnectPointInfo[checked((int)list->PointCount)];
        var rows = (NifConnectPoint*)(void*)list->Points;
        for (var index = 0; index < points.Length; ++index)
        {
            var row = rows + index;
            points[index] = new NifConnectPointInfo(
                checked((int)row->Block), Utf8.Read(row->BlockName) ?? string.Empty, Utf8.Read(row->Parent) ?? string.Empty,
                Utf8.Read(row->Name) ?? string.Empty, new[] { row->Rotation[0], row->Rotation[1], row->Rotation[2], row->Rotation[3] },
                new Vector3(row->Translation[0], row->Translation[1], row->Translation[2]), row->Scale,
                new Vector3(row->WorldPosition[0], row->WorldPosition[1], row->WorldPosition[2]),
                (NifConnectPointResolution)(int)row->Resolution, row->IsCpa != 0);
        }
        var targets = new string[checked((int)list->ChildTargetCount)];
        var names = (IntPtr*)(void*)list->ChildTargets;
        for (var index = 0; index < targets.Length; ++index) targets[index] = Utf8.Read(names[index]) ?? string.Empty;
        return new NifConnectPointSet(points, targets, list->HasSkinnedChildren != 0);
    }
}

public enum NifEmitterKind
{
    Box = 0,
    Cylinder = 1,
    Sphere = 2,
    Mesh = 3,
}

// Invariant: Target and EmitterObject are block references, -1 when unused or absent; MeshBlocks is only filled for Mesh emitters.
public sealed record NifParticleEmitter(
    NifEmitterKind Kind, int Block, string Name, uint Order, int Target, bool Active, float Speed, float SpeedVariation,
    float Declination, float DeclinationVariation, float PlanarAngle, float PlanarAngleVariation, Vector4 InitialColor,
    float InitialRadius, float RadiusVariation, float LifeSpan, float LifeSpanVariation, int EmitterObject, float Width,
    float Height, float Depth, float Radius, uint InitialVelocityType, uint EmissionType, Vector3 EmissionAxis,
    IReadOnlyList<int> MeshBlocks);

public static unsafe class NifParticleEmitters
{
    // Invariant: one entry per NiPSys box, cylinder, sphere and mesh emitter block, in NIF order.
    public static IReadOnlyList<NifParticleEmitter> Read(ReadOnlySpan<byte> nifBytes)
    {
        if (nifBytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(nifBytes));
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = nifBytes)
        {
            Call.Check(RadicleNative.NifParticlesRead(pointer, (nuint)nifBytes.Length, &handle));
        }
        try
        {
            nuint count = 0;
            Call.Check(RadicleNative.NifParticlesEmitterCount(handle, &count));
            var emitters = new List<NifParticleEmitter>(checked((int)count));
            for (nuint index = 0; index < count; ++index) emitters.Add(ReadEmitter(handle, index));
            return emitters;
        }
        finally
        {
            RadicleNative.NifParticlesDestroy(handle);
        }
    }

    private static NifParticleEmitter ReadEmitter(IntPtr handle, nuint index)
    {
        NifParticleEmitterInfo info;
        Call.Check(RadicleNative.NifParticlesEmitter(handle, index, &info));
        var meshBlocks = new int[checked((int)info.EmitterMeshCount)];
        for (var mesh = 0; mesh < meshBlocks.Length; ++mesh)
        {
            int block = -1;
            Call.Check(RadicleNative.NifParticlesEmitterMesh(handle, index, (nuint)mesh, &block));
            meshBlocks[mesh] = block;
        }
        return new NifParticleEmitter(
            (NifEmitterKind)(int)info.Kind, checked((int)info.Block), Utf8.Read(info.Name) ?? string.Empty, info.Order, info.Target,
            info.Active != 0, info.Speed, info.SpeedVariation, info.Declination, info.DeclinationVariation, info.PlanarAngle,
            info.PlanarAngleVariation, new Vector4(info.InitialColor[0], info.InitialColor[1], info.InitialColor[2], info.InitialColor[3]),
            info.InitialRadius, info.RadiusVariation, info.LifeSpan, info.LifeSpanVariation, info.EmitterObject, info.Width,
            info.Height, info.Depth, info.Radius, info.InitialVelocityType, info.EmissionType,
            new Vector3(info.EmissionAxis[0], info.EmissionAxis[1], info.EmissionAxis[2]), meshBlocks);
    }
}

public sealed record NifStudioEdit(byte[] Nif, string ReportJson);

// Invariant: Files holds the texture files one after another in the order of the report's files list.
public sealed record NifStudioGltf(byte[] Glb, byte[] Files, string ReportJson);

// Invariant: requests and reports are the JSON objects of the radicle_nif_* and radicle_slider_* studio exports in c_api_nif.h.
public static unsafe class NifStudio
{
    public static string SliderList(ReadOnlySpan<byte> nif, string requestJson) => WithNif(nif, handle =>
    {
        byte* report = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifSliderListJson(handle, requestJson, &report, &size));
        return Call.TakeText(report, size);
    });

    public static NifStudioEdit SliderApply(ReadOnlySpan<byte> nif, string requestJson) => WithNif(nif, handle =>
    {
        byte* bytes = null, report = null;
        nuint size = 0, reportSize = 0;
        Call.Check(RadicleNative.NifSliderApplyJson(handle, requestJson, &bytes, &size, &report, &reportSize));
        return new NifStudioEdit(Call.TakeBytes(bytes, size), Call.TakeText(report, reportSize));
    });

    public static NifStudioEdit SliderConform(ReadOnlySpan<byte> body, ReadOnlySpan<byte> outfit, string requestJson)
    {
        NifReportOutput made = default;
        fixed (byte* bodyPointer = body)
        fixed (byte* outfitPointer = outfit)
        {
            Call.Check(RadicleNative.NifSliderConformJson(bodyPointer, (nuint)body.Length, outfitPointer, (nuint)outfit.Length, requestJson, &made));
        }
        return new NifStudioEdit(Call.TakeBytes((byte*)made.Bytes, made.Size), Call.TakeText((byte*)made.Report, made.ReportSize));
    }

    public static string SliderPresetsList(string requestJson)
    {
        byte* report = null;
        nuint size = 0;
        Call.Check(RadicleNative.SliderPresetsListJson(requestJson, &report, &size));
        return Call.TakeText(report, size);
    }

    public static string SliderPresetWeights(ReadOnlySpan<byte> nif, string requestJson) => WithNif(nif, handle =>
    {
        byte* report = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifSliderPresetWeightsJson(handle, requestJson, &report, &size));
        return Call.TakeText(report, size);
    });

    public static string SliderPresetSave(string requestJson)
    {
        byte* report = null;
        nuint size = 0;
        Call.Check(RadicleNative.SliderPresetSaveJson(requestJson, &report, &size));
        return Call.TakeText(report, size);
    }

    public static string SliderCategories(string requestJson)
    {
        byte* report = null;
        nuint size = 0;
        Call.Check(RadicleNative.SliderCategoriesJson(requestJson, &report, &size));
        return Call.TakeText(report, size);
    }

    public static string SliderBatchBuild(string requestJson)
    {
        byte* report = null;
        nuint size = 0;
        Call.Check(RadicleNative.SliderBatchBuildJson(requestJson, &report, &size));
        return Call.TakeText(report, size);
    }

    public static NifStudioGltf GltfExport(ReadOnlySpan<byte> nif, string? optionsJson = null, AssetResolver? assets = null)
    {
        if (assets is null) return WithNif(nif, handle => Export(handle, IntPtr.Zero, optionsJson));
        using var use = assets.Use();
        var pointer = use.Pointer;
        return WithNif(nif, handle => Export(handle, pointer, optionsJson));
    }

    public static byte[] GltfImport(ReadOnlySpan<byte> gltf, ReadOnlySpan<byte> skeleton = default, string? optionsJson = null)
    {
        byte* bytes = null;
        nuint size = 0;
        fixed (byte* gltfPointer = gltf)
        fixed (byte* skeletonPointer = skeleton)
        {
            Call.Check(RadicleNative.NifGltfImport(gltfPointer, (nuint)gltf.Length, skeletonPointer, (nuint)skeleton.Length, optionsJson, &bytes, &size));
        }
        return Call.TakeBytes(bytes, size);
    }

    public static NifStudioEdit ShapeOp(ReadOnlySpan<byte> nif, string requestJson) => WithNif(nif, handle =>
    {
        byte* bytes = null, report = null;
        nuint size = 0, reportSize = 0;
        Call.Check(RadicleNative.NifShapeOpJson(handle, requestJson, &bytes, &size, &report, &reportSize));
        return new NifStudioEdit(Call.TakeBytes(bytes, size), Call.TakeText(report, reportSize));
    });

    public static NifStudioEdit BlockOp(ReadOnlySpan<byte> nif, string requestJson) => WithNif(nif, handle =>
    {
        byte* bytes = null, report = null;
        nuint size = 0, reportSize = 0;
        Call.Check(RadicleNative.NifBlockOpJson(handle, requestJson, &bytes, &size, &report, &reportSize));
        return new NifStudioEdit(Call.TakeBytes(bytes, size), Call.TakeText(report, reportSize));
    });

    public static byte[] Fix(ReadOnlySpan<byte> nif, string? check = null) => WithNif(nif, handle =>
    {
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifFix(handle, check, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    });

    public static byte[] VertexColor(ReadOnlySpan<byte> nif, string requestJson) => WithNif(nif, handle =>
    {
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifVertexColorJson(handle, requestJson, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    });

    public static byte[] ApplyConnectPointEdits(ReadOnlySpan<byte> nif, string editsJson) => WithNif(nif, handle =>
    {
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifConnectPointsApplyJson(handle, editsJson, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    });

    public static string PoseList(ReadOnlySpan<byte> nif, string requestJson) => WithNif(nif, handle =>
    {
        byte* report = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifPoseListJson(handle, requestJson, &report, &size));
        return Call.TakeText(report, size);
    });

    public static string MaterialLink(ReadOnlySpan<byte> nif, string requestJson, AssetResolver? assets = null)
    {
        if (assets is null) return WithNif(nif, handle => Link(handle, IntPtr.Zero, requestJson));
        using var use = assets.Use();
        var pointer = use.Pointer;
        return WithNif(nif, handle => Link(handle, pointer, requestJson));
    }

    public static byte[] CollisionSet(ReadOnlySpan<byte> nif, string nodeName, byte[] packfile, uint bodyId) => WithNif(nif, handle =>
    {
        byte* bytes = null;
        nuint size = 0;
        fixed (byte* pack = packfile)
        {
            Call.Check(RadicleNative.NifCollisionSet(handle, nodeName, pack, (nuint)packfile.Length, bodyId, &bytes, &size));
        }
        return Call.TakeBytes(bytes, size);
    });

    public static byte[] CollisionRemove(ReadOnlySpan<byte> nif, string nodeName) => WithNif(nif, handle =>
    {
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifCollisionRemove(handle, nodeName, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    });

    private static NifStudioGltf Export(IntPtr nif, IntPtr assets, string? optionsJson)
    {
        NifGltfOutput made = default;
        Call.Check(RadicleNative.NifGltfExport(nif, assets, optionsJson, &made));
        return new NifStudioGltf(Call.TakeBytes((byte*)made.Glb, made.GlbSize), Call.TakeBytes((byte*)made.Files, made.FilesSize),
            Call.TakeText((byte*)made.Report, made.ReportSize));
    }

    private static string Link(IntPtr nif, IntPtr assets, string requestJson)
    {
        byte* report = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifMaterialLinkJson(nif, assets, requestJson, &report, &size));
        return Call.TakeText(report, size);
    }

    public static string DescribeJson(ReadOnlySpan<byte> nif) => WithNif(nif, handle =>
    {
        byte* json = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifDescribeJson(handle, &json, &size));
        return Call.TakeText(json, size);
    });

    public static string CollisionReportJson(ReadOnlySpan<byte> nif) => WithNif(nif, handle =>
    {
        byte* json = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifCollisionReportJson(handle, &json, &size));
        return Call.TakeText(json, size);
    });

    public static string ControllerKeysJson(ReadOnlySpan<byte> nif, int block) => WithNif(nif, handle =>
    {
        byte* json = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifControllerKeysJson(handle, checked((uint)block), &json, &size));
        return Call.TakeText(json, size);
    });

    public static string SkinInfluencesJson(ReadOnlySpan<byte> nif, int block, int vertex) => WithNif(nif, handle =>
    {
        byte* json = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifSkinInfluencesJson(handle, checked((uint)block), checked((uint)vertex), &json, &size));
        return Call.TakeText(json, size);
    });

    public static string SkinInfluencedByJson(ReadOnlySpan<byte> nif, int block, int bone, float minimum) => WithNif(nif, handle =>
    {
        byte* json = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifSkinInfluencedByJson(handle, checked((uint)block), bone, minimum, &json, &size));
        return Call.TakeText(json, size);
    });

    public static string SkinReportJson(ReadOnlySpan<byte> nif, int block) => WithNif(nif, handle =>
    {
        byte* json = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifSkinReportJson(handle, checked((uint)block), &json, &size));
        return Call.TakeText(json, size);
    });

    // Constraint: a null block binds every skinned shape; skeletonNifPath is optional.
    public static string SkinBindingJson(ReadOnlySpan<byte> nif, string skeletonHkxPath, int? block = null,
        string? skeletonNifPath = null)
    {
        ArgumentException.ThrowIfNullOrEmpty(skeletonHkxPath);
        return WithNif(nif, handle =>
        {
            var wanted = block is { } value ? checked((uint)value) : 0u;
            byte* json = null;
            nuint size = 0;
            Call.Check(RadicleNative.NifSkinBindingJson(handle, block.HasValue ? &wanted : null, skeletonHkxPath,
                skeletonNifPath, &json, &size));
            return Call.TakeText(json, size);
        });
    }

    private static T WithNif<T>(ReadOnlySpan<byte> nifBytes, Func<IntPtr, T> run)
    {
        if (nifBytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(nifBytes));
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = nifBytes)
        {
            Call.Check(RadicleNative.NifRead(pointer, (nuint)nifBytes.Length, &handle));
        }
        try
        {
            return run(handle);
        }
        finally
        {
            RadicleNative.NifDestroy(handle);
        }
    }
}

public sealed record NifSkinFinding(bool IsError, string Where, string What);

public sealed record NifSkinValidation(
    int Block, int Bones, int BindTransforms, int UsedBones, int Errors, int Warnings, NifSkinFinding[] Findings);

public readonly record struct NifSkinInfluence(int Bone, float Weight);

public sealed record NifBoneVertices(float Weight, Vector3 BoundsMin, Vector3 BoundsMax, uint[] Vertices);

public sealed record NifSkinEdit(
    byte[] Bytes, string[] Skipped, int VerticesChanged, float MaxWeightChange, int Mirrored, int NoPartnerVertex,
    int AmbiguousVertex, int NoPartnerBone, int UnconfirmedBone, float Worst);

public sealed record NifFileCheck(string Name, string Failure, bool Fixable);

public static unsafe class NifSkinEdits
{
    private delegate T NifUse<T>(IntPtr nif);

    public static NifSkinValidation Validate(ReadOnlySpan<byte> nifBytes, int block) => With(nifBytes, nif =>
    {
        NifSkinReportInfo info;
        byte* levels = null;
        nuint count = 0;
        IntPtr* where = null;
        IntPtr* what = null;
        Call.Check(RadicleNative.NifSkinValidate(nif, checked((uint)block), &info, &levels, &count, &where, &what));
        var severities = Call.TakeBytes(levels, count);
        var places = Call.TakeStrings(where, count);
        var texts = Call.TakeStrings(what, count);
        var findings = new NifSkinFinding[severities.Length];
        for (var index = 0; index < findings.Length; ++index)
        {
            findings[index] = new NifSkinFinding(severities[index] == 0, places[index], texts[index]);
        }
        return new NifSkinValidation(checked((int)info.Block), checked((int)info.Bones), checked((int)info.BindTransforms),
            checked((int)info.UsedBones), checked((int)info.Errors), checked((int)info.Warnings), findings);
    });

    public static NifSkinInfluence[] VertexInfluences(ReadOnlySpan<byte> nifBytes, int block, int vertex) => With(nifBytes, nif =>
    {
        byte* bones = null;
        float* weights = null;
        nuint count = 0;
        Call.Check(RadicleNative.NifSkinVertexInfluences(nif, checked((uint)block), checked((uint)vertex), &bones, &weights, &count));
        var slots = Call.TakeBytes(bones, count);
        var values = Call.TakeFloats(weights, count);
        var influences = new NifSkinInfluence[slots.Length];
        for (var index = 0; index < influences.Length; ++index) influences[index] = new NifSkinInfluence(slots[index], values[index]);
        return influences;
    });

    public static NifBoneVertices BoneVertices(ReadOnlySpan<byte> nifBytes, int block, int bone, float minimum = 0) => With(nifBytes, nif =>
    {
        NifBoneInfluenceInfo info;
        uint* vertices = null;
        nuint count = 0;
        Call.Check(RadicleNative.NifSkinBoneVertices(nif, checked((uint)block), bone, minimum, &info, &vertices, &count));
        return new NifBoneVertices(info.Weight, new Vector3(info.BoundsMin[0], info.BoundsMin[1], info.BoundsMin[2]),
            new Vector3(info.BoundsMax[0], info.BoundsMax[1], info.BoundsMax[2]), Call.TakeNodeRefs(vertices, count));
    });

    public static NifSkinEdit CopyBone(ReadOnlySpan<byte> nifBytes, int block, int fromBone, int toBone, bool keepSource = false) =>
        With(nifBytes, nif =>
        {
            var request = new NifSkinCopyRequest { FromBone = fromBone, ToBone = toBone, KeepSource = keepSource ? 1 : 0 };
            NifSkinEditResult result;
            Call.Check(RadicleNative.NifSkinCopyBone(nif, checked((uint)block), &request, &result));
            return Take(result);
        });

    public static NifSkinEdit MirrorWeights(ReadOnlySpan<byte> nifBytes, int block, int lane, bool fromPositiveSide,
        float vertexTolerance, float boneTolerance = 0) => With(nifBytes, nif =>
    {
        var request = new NifSkinMirrorRequest
        {
            Lane = checked((uint)lane),
            FromPositiveSide = fromPositiveSide ? 1 : 0,
            VertexTolerance = vertexTolerance,
            BoneTolerance = boneTolerance,
        };
        NifSkinEditResult result;
        Call.Check(RadicleNative.NifSkinMirrorWeights(nif, checked((uint)block), &request, &result));
        return Take(result);
    });

    public static byte[] WriteUvs(ReadOnlySpan<byte> nifBytes, int block, int channel, ReadOnlySpan<Vector2> uvs)
    {
        if (uvs.IsEmpty) throw new ArgumentException("one UV pair per vertex is required", nameof(uvs));
        var values = MemoryMarshal.Cast<Vector2, float>(uvs).ToArray();
        return With(nifBytes, nif =>
        {
            byte* bytes = null;
            nuint size = 0;
            fixed (float* pointer = values)
            {
                Call.Check(RadicleNative.NifShapeUvWrite(nif, checked((uint)block), channel, pointer,
                    (nuint)(values.Length / 2), &bytes, &size));
            }
            return Call.TakeBytes(bytes, size);
        });
    }

    public static NifFileCheck[] VerifyFile(string path)
    {
        ArgumentException.ThrowIfNullOrEmpty(path);
        IntPtr* names = null;
        IntPtr* failures = null;
        byte* fixable = null;
        nuint count = 0;
        Call.Check(RadicleNative.NifVerifyFileChecks(path, &names, &failures, &fixable, &count));
        var labels = Call.TakeStrings(names, count);
        var messages = Call.TakeStrings(failures, count);
        var flags = Call.TakeBytes(fixable, count);
        var checks = new NifFileCheck[labels.Length];
        for (var index = 0; index < checks.Length; ++index) checks[index] = new NifFileCheck(labels[index], messages[index], flags[index] != 0);
        return checks;
    }

    private static NifSkinEdit Take(NifSkinEditResult result)
    {
        var bytes = Call.TakeBytes((byte*)result.Bytes, result.Size);
        var skipped = Call.TakeStrings((IntPtr*)result.Skipped, result.SkippedCount);
        var report = result.Report;
        return new NifSkinEdit(bytes, skipped, checked((int)report.VerticesChanged), report.MaxWeightChange,
            checked((int)report.Mirrored), checked((int)report.NoPartnerVertex), checked((int)report.AmbiguousVertex),
            checked((int)report.NoPartnerBone), checked((int)report.UnconfirmedBone), report.Worst);
    }

    private static T With<T>(ReadOnlySpan<byte> nifBytes, NifUse<T> use)
    {
        if (nifBytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(nifBytes));
        IntPtr nif = IntPtr.Zero;
        fixed (byte* pointer = nifBytes)
        {
            Call.Check(RadicleNative.NifRead(pointer, (nuint)nifBytes.Length, &nif));
        }
        try
        {
            return use(nif);
        }
        finally
        {
            RadicleNative.NifDestroy(nif);
        }
    }
}

[Flags]
public enum BsxFlags : uint
{
    None = 0,
    Animated = 1u << 0,
    Havok = 1u << 1,
    Addon = 1u << 4,
    EditorMarker = 1u << 5,
    Breakable = 1u << 12,
    SearchedBreakable = 1u << 13,
    Conveyor = 1u << 14,
    SearchedConveyor = 1u << 15,
}

public sealed record NifStringExtraDataInfo(int Block, int OwnerBlock, string Name, string Value);

public static unsafe class NifExtraData
{
    /// <summary>One entry per NiStringExtraData block, in block order.</summary>
    public static IReadOnlyList<NifStringExtraDataInfo> ReadStringExtraData(ReadOnlySpan<byte> nifBytes)
    {
        if (nifBytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(nifBytes));
        IntPtr nif = IntPtr.Zero;
        fixed (byte* pointer = nifBytes)
        {
            Call.Check(RadicleNative.NifRead(pointer, (nuint)nifBytes.Length, &nif));
        }
        try
        {
            NifStringExtraDataList* list = null;
            Call.Check(RadicleNative.NifStringExtraDataDecode(nif, &list));
            try
            {
                var rows = (NifStringExtraData*)(void*)list->Entries;
                var entries = new NifStringExtraDataInfo[checked((int)list->EntryCount)];
                for (var index = 0; index < entries.Length; ++index)
                {
                    var row = rows + index;
                    entries[index] = new NifStringExtraDataInfo(
                        checked((int)row->Block), row->OwnerBlock, Latin1(row->Name), Latin1(row->Value));
                }
                return entries;
            }
            finally
            {
                RadicleNative.NifStringExtraDataFree(list);
            }
        }
        finally
        {
            RadicleNative.NifDestroy(nif);
        }
    }

    /// <summary>Reads the BSXFlags bitmask from a BSXFlags block by index.</summary>
    public static BsxFlags ReadBsxFlags(ReadOnlySpan<byte> nifBytes, int block)
    {
        if (nifBytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(nifBytes));
        ArgumentOutOfRangeException.ThrowIfNegative(block);
        IntPtr nif = IntPtr.Zero;
        fixed (byte* pointer = nifBytes)
        {
            Call.Check(RadicleNative.NifRead(pointer, (nuint)nifBytes.Length, &nif));
        }
        try
        {
            uint flags = 0;
            Call.Check(RadicleNative.NifReadBsxFlags(nif, checked((uint)block), &flags));
            return (BsxFlags)flags;
        }
        finally
        {
            RadicleNative.NifDestroy(nif);
        }
    }

    /// <summary>Generates node collision (kind: "box", "hull", or "mesh"; massKg 0 is static) and returns the updated NIF bytes.</summary>
    public static byte[] GenerateCollision(ReadOnlySpan<byte> nifBytes, string nodeName, string kind, float massKg)
    {
        if (nifBytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(nifBytes));
        ArgumentNullException.ThrowIfNull(nodeName);
        ArgumentNullException.ThrowIfNull(kind);
        IntPtr nif = IntPtr.Zero;
        fixed (byte* pointer = nifBytes)
        {
            Call.Check(RadicleNative.NifRead(pointer, (nuint)nifBytes.Length, &nif));
        }
        try
        {
            byte* outBytes = null;
            nuint outSize = 0;
            Call.Check(RadicleNative.NifCollisionGenerate(nif, nodeName, kind, massKg, &outBytes, &outSize));
            return Call.TakeBytes(outBytes, outSize);
        }
        finally
        {
            RadicleNative.NifDestroy(nif);
        }
    }

    private static string Latin1(IntPtr text) =>
        Encoding.Latin1.GetString(MemoryMarshal.CreateReadOnlySpanFromNullTerminated((byte*)text));
}
