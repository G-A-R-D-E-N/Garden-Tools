using System;
using System.Collections.Generic;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public readonly record struct HkxEditResult(byte[] Bytes, string Report);

public sealed record HkxSkeletonBriefDto(
    [property: JsonPropertyName("name")] string Name,
    [property: JsonPropertyName("bone_count")] int BoneCount);

public sealed record HkxPhysicsLoadFindingDto(
    [property: JsonPropertyName("severity")] string Severity,
    [property: JsonPropertyName("message")] string Message,
    [property: JsonPropertyName("hint")] string Hint);

public sealed record HkxRagdollShapeDto(
    [property: JsonPropertyName("id")] int Id,
    [property: JsonPropertyName("kind")] string Kind,
    [property: JsonPropertyName("radius")] float? Radius,
    [property: JsonPropertyName("half_extents")] IReadOnlyList<float?> HalfExtents,
    [property: JsonPropertyName("children")] IReadOnlyList<int> Children,
    [property: JsonPropertyName("vertex_count")] int VertexCount,
    [property: JsonPropertyName("face_count")] int FaceCount);

public sealed record HkxRagdollBodyDto(
    [property: JsonPropertyName("id")] int Id,
    [property: JsonPropertyName("name")] string Name,
    [property: JsonPropertyName("shape_id")] int ShapeId,
    [property: JsonPropertyName("bone_index")] int BoneIndex,
    [property: JsonPropertyName("mass")] float? Mass,
    [property: JsonPropertyName("center_of_mass")] IReadOnlyList<float?> CenterOfMass,
    [property: JsonPropertyName("position")] IReadOnlyList<float?> Position,
    [property: JsonPropertyName("rotation")] IReadOnlyList<float?> Rotation);

public sealed record HkxConstraintFrameDto(
    [property: JsonPropertyName("pivot")] IReadOnlyList<float?> Pivot,
    [property: JsonPropertyName("axes")] IReadOnlyList<IReadOnlyList<float?>> Axes,
    [property: JsonPropertyName("world_pivot")] IReadOnlyList<float?> WorldPivot,
    [property: JsonPropertyName("world_axes")] IReadOnlyList<IReadOnlyList<float?>> WorldAxes);

public sealed record HkxRagdollConstraintDto(
    [property: JsonPropertyName("id")] int Id,
    [property: JsonPropertyName("kind")] string Kind,
    [property: JsonPropertyName("body_a")] int BodyA,
    [property: JsonPropertyName("body_b")] int BodyB,
    [property: JsonPropertyName("min_angle")] float? MinAngle,
    [property: JsonPropertyName("max_angle")] float? MaxAngle,
    [property: JsonPropertyName("twist_min_angle")] float? TwistMinAngle,
    [property: JsonPropertyName("twist_max_angle")] float? TwistMaxAngle,
    [property: JsonPropertyName("cone_max_angle")] float? ConeMaxAngle,
    [property: JsonPropertyName("plane_min_angle")] float? PlaneMinAngle,
    [property: JsonPropertyName("plane_max_angle")] float? PlaneMaxAngle,
    [property: JsonPropertyName("friction")] float? Friction,
    [property: JsonPropertyName("cone_angle_mode")] int? ConeAngleMode,
    [property: JsonPropertyName("plane_angle_mode")] int? PlaneAngleMode,
    [property: JsonPropertyName("has_preview_limits")] bool HasPreviewLimits,
    [property: JsonPropertyName("frame_a")] HkxConstraintFrameDto? FrameA,
    [property: JsonPropertyName("frame_b")] HkxConstraintFrameDto? FrameB,
    [property: JsonPropertyName("twist_axis")] int TwistAxis,
    [property: JsonPropertyName("twist_ref_axis")] int TwistRefAxis,
    [property: JsonPropertyName("cone_twist_axis")] int ConeTwistAxis,
    [property: JsonPropertyName("cone_ref_axis")] int ConeRefAxis,
    [property: JsonPropertyName("limit_axis")] int LimitAxis);

public sealed record HkxRagdollBoneBindingDto(
    [property: JsonPropertyName("bone_index")] int BoneIndex,
    [property: JsonPropertyName("body_id")] int BodyId);

public sealed record HkxRagdollCapsuleDto(
    [property: JsonPropertyName("shape")] int Shape,
    [property: JsonPropertyName("a")] IReadOnlyList<float?> A,
    [property: JsonPropertyName("b")] IReadOnlyList<float?> B,
    [property: JsonPropertyName("radius")] float? Radius,
    [property: JsonPropertyName("editable")] bool Editable,
    [property: JsonPropertyName("reason")] string Reason);

public sealed record HkxRagdollMaterialDto(
    [property: JsonPropertyName("material")] int Material,
    [property: JsonPropertyName("dynamic_friction")] float? DynamicFriction,
    [property: JsonPropertyName("static_friction")] float? StaticFriction,
    [property: JsonPropertyName("restitution")] float? Restitution,
    [property: JsonPropertyName("shared")] bool Shared);

public sealed record HkxRagdollValidationFindingDto(
    [property: JsonPropertyName("level")] string Level,
    [property: JsonPropertyName("where")] string Where,
    [property: JsonPropertyName("message")] string Message);

public sealed record HkxRagdollDocumentDto(
    [property: JsonPropertyName("status")] string Status,
    [property: JsonPropertyName("status_label")] string StatusLabel,
    [property: JsonPropertyName("headline")] string Headline,
    [property: JsonPropertyName("hint")] string Hint,
    [property: JsonPropertyName("findings")] IReadOnlyList<HkxPhysicsLoadFindingDto> Findings,
    [property: JsonPropertyName("file_version")] int? FileVersion,
    [property: JsonPropertyName("pointer_size")] int? PointerSize,
    [property: JsonPropertyName("failing_stage")] string FailingStage,
    [property: JsonPropertyName("body_count")] int BodyCount,
    [property: JsonPropertyName("usable_bodies")] int UsableBodies,
    [property: JsonPropertyName("skipped_bodies")] int SkippedBodies,
    [property: JsonPropertyName("skipped_constraints")] int SkippedConstraints,
    [property: JsonPropertyName("shape_count")] int ShapeCount,
    [property: JsonPropertyName("constraint_count")] int ConstraintCount,
    [property: JsonPropertyName("mappings")] int Mappings,
    [property: JsonPropertyName("class_counts")] IReadOnlyDictionary<string, int> ClassCounts,
    [property: JsonPropertyName("loaded")] bool Loaded,
    [property: JsonPropertyName("read_status")] string ReadStatus,
    [property: JsonPropertyName("measures_error")] string? MeasuresError = null,
    [property: JsonPropertyName("shapes")] IReadOnlyList<HkxRagdollShapeDto>? Shapes = null,
    [property: JsonPropertyName("bodies")] IReadOnlyList<HkxRagdollBodyDto>? Bodies = null,
    [property: JsonPropertyName("constraints")] IReadOnlyList<HkxRagdollConstraintDto>? Constraints = null,
    [property: JsonPropertyName("bone_bindings")] IReadOnlyList<HkxRagdollBoneBindingDto>? BoneBindings = null,
    [property: JsonPropertyName("capsules")] IReadOnlyList<HkxRagdollCapsuleDto>? Capsules = null,
    [property: JsonPropertyName("materials")] IReadOnlyList<HkxRagdollMaterialDto>? Materials = null,
    [property: JsonPropertyName("mapping_total")] int? MappingTotal = null,
    [property: JsonPropertyName("skeleton")] HkxSkeletonBriefDto? Skeleton = null,
    [property: JsonPropertyName("animation_skeleton")] HkxSkeletonBriefDto? AnimationSkeleton = null,
    [property: JsonPropertyName("validation")] IReadOnlyList<HkxRagdollValidationFindingDto>? Validation = null,
    [property: JsonPropertyName("unsupported_shape_bodies")] int UnsupportedShapeBodies = 0,
    [property: JsonPropertyName("unsupported_shape_classes")] IReadOnlyDictionary<string, int>? UnsupportedShapeClasses = null);

public sealed record HkxMapperTransformDto(
    [property: JsonPropertyName("translation")] IReadOnlyList<float?> Translation,
    [property: JsonPropertyName("rotation")] IReadOnlyList<float?> Rotation,
    [property: JsonPropertyName("scale")] IReadOnlyList<float?> Scale);

public sealed record HkxMapperRowDto(
    [property: JsonPropertyName("bone_a")] short BoneA,
    [property: JsonPropertyName("bone_b")] short BoneB,
    [property: JsonPropertyName("bone_a_name")] string BoneAName,
    [property: JsonPropertyName("bone_b_name")] string BoneBName,
    [property: JsonPropertyName("transform")] HkxMapperTransformDto Transform,
    [property: JsonPropertyName("recompute_error")] string? RecomputeError = null,
    [property: JsonPropertyName("recomputed")] HkxMapperTransformDto? Recomputed = null,
    [property: JsonPropertyName("translation_delta")] float? TranslationDelta = null,
    [property: JsonPropertyName("rotation_delta")] float? RotationDelta = null);

public sealed record HkxMapperChainDto(
    [property: JsonPropertyName("start_bone_a")] short StartBoneA,
    [property: JsonPropertyName("end_bone_a")] short EndBoneA,
    [property: JsonPropertyName("start_bone_b")] short StartBoneB,
    [property: JsonPropertyName("end_bone_b")] short EndBoneB,
    [property: JsonPropertyName("start_a_from_b")] HkxMapperTransformDto StartAFromB,
    [property: JsonPropertyName("end_a_from_b")] HkxMapperTransformDto EndAFromB);

public sealed record HkxSkeletonMapperDto(
    [property: JsonPropertyName("object_index")] int ObjectIndex,
    [property: JsonPropertyName("skeleton_a")] HkxSkeletonBriefDto SkeletonA,
    [property: JsonPropertyName("skeleton_b")] HkxSkeletonBriefDto SkeletonB,
    [property: JsonPropertyName("mapping_type")] int MappingType,
    [property: JsonPropertyName("keep_unmapped_local")] bool KeepUnmappedLocal,
    [property: JsonPropertyName("unmapped_bones")] IReadOnlyList<short> UnmappedBones,
    [property: JsonPropertyName("extracted_motion")] HkxMapperTransformDto ExtractedMotion,
    [property: JsonPropertyName("rows")] IReadOnlyList<HkxMapperRowDto> Rows,
    [property: JsonPropertyName("chains")] IReadOnlyList<HkxMapperChainDto> Chains,
    [property: JsonPropertyName("row_total")] int RowTotal,
    [property: JsonPropertyName("chain_total")] int ChainTotal);

public sealed record HkxMappersDocumentDto(
    [property: JsonPropertyName("mapper_count")] int MapperCount,
    [property: JsonPropertyName("recompute")] bool Recompute,
    [property: JsonPropertyName("source_sha256")] string SourceSha256,
    [property: JsonPropertyName("mappers")] IReadOnlyList<HkxSkeletonMapperDto> Mappers);

public static unsafe class HkxEdit
{
    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        PropertyNameCaseInsensitive = false,
    };

    public static (byte[] Bytes, bool Changed) SkeletonEdit(ReadOnlySpan<byte> packfile, string editsJson)
    {
        byte* bytes = null;
        nuint size = 0;
        int changed = 0;
        fixed (byte* p = packfile) Call.Check(RadicleNative.HkxSkeletonEdit(p, (nuint)packfile.Length, editsJson, &bytes, &size, &changed));
        return (Call.TakeBytes(bytes, size), changed != 0);
    }

    public static string SkeletonPreviewJson(ReadOnlySpan<byte> packfile, string? editsJson = null)
    {
        byte* json = null;
        nuint size = 0;
        fixed (byte* p = packfile) Call.Check(RadicleNative.HkxSkeletonPreviewJson(p, (nuint)packfile.Length, editsJson, &json, &size));
        return Call.TakeText(json, size);
    }

    public static string MappersJson(ReadOnlySpan<byte> packfile, bool recompute = false)
    {
        byte* json = null;
        nuint size = 0;
        fixed (byte* p = packfile) Call.Check(RadicleNative.HkxMappersJson(p, (nuint)packfile.Length, recompute ? 1 : 0, &json, &size));
        return Call.TakeText(json, size);
    }

    public static HkxMappersDocumentDto ReadMappers(ReadOnlySpan<byte> packfile, bool recompute = false) =>
        ParseMappersJson(MappersJson(packfile, recompute));

    public static HkxMappersDocumentDto ParseMappersJson(string json)
    {
        ArgumentNullException.ThrowIfNull(json);
        return JsonSerializer.Deserialize<HkxMappersDocumentDto>(json, JsonOptions)
            ?? throw new JsonException("Mappers JSON deserialized to null.");
    }

    public static byte[] MapperEdit(ReadOnlySpan<byte> packfile, int mapperIndex, string editsJson)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(mapperIndex);
        byte* bytes = null;
        nuint size = 0;
        fixed (byte* p = packfile) Call.Check(RadicleNative.HkxMapperEdit(p, (nuint)packfile.Length, (nuint)mapperIndex, editsJson, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    }

    public static string RagdollJson(ReadOnlySpan<byte> packfile)
    {
        byte* json = null;
        nuint size = 0;
        fixed (byte* p = packfile) Call.Check(RadicleNative.HkxRagdollJson(p, (nuint)packfile.Length, &json, &size));
        return Call.TakeText(json, size);
    }

    public static HkxRagdollDocumentDto ReadRagdoll(ReadOnlySpan<byte> packfile) =>
        ParseRagdollJson(RagdollJson(packfile));

    public static HkxRagdollDocumentDto ParseRagdollJson(string json)
    {
        ArgumentNullException.ThrowIfNull(json);
        return JsonSerializer.Deserialize<HkxRagdollDocumentDto>(json, JsonOptions)
            ?? throw new JsonException("Ragdoll JSON deserialized to null.");
    }

    public static byte[] RagdollEdit(ReadOnlySpan<byte> packfile, string editsJson)
    {
        byte* bytes = null;
        nuint size = 0;
        fixed (byte* p = packfile) Call.Check(RadicleNative.HkxRagdollEdit(p, (nuint)packfile.Length, editsJson, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    }

    public static string RagdollPreviewJson(ReadOnlySpan<byte> packfile, string? optionsJson = null)
    {
        byte* json = null;
        nuint size = 0;
        fixed (byte* p = packfile) Call.Check(RadicleNative.HkxRagdollPreviewJson(p, (nuint)packfile.Length, optionsJson, &json, &size));
        return Call.TakeText(json, size);
    }

    public static HkxEditResult ClipEdit(ReadOnlySpan<byte> packfile, string requestJson)
    {
        byte* bytes = null;
        byte* report = null;
        nuint size = 0;
        nuint reportSize = 0;
        fixed (byte* p = packfile) Call.Check(RadicleNative.HkxClipEdit(p, (nuint)packfile.Length, requestJson, &bytes, &size, &report, &reportSize));
        return Take(bytes, size, report, reportSize);
    }

    public static HkxEditResult BehaviorEdit(ReadOnlySpan<byte> packfile, string editsJson)
    {
        byte* bytes = null;
        byte* report = null;
        nuint size = 0;
        nuint reportSize = 0;
        fixed (byte* p = packfile) Call.Check(RadicleNative.HkxBehaviorEdit(p, (nuint)packfile.Length, editsJson, &bytes, &size, &report, &reportSize));
        return Take(bytes, size, report, reportSize);
    }

    public static HkxEditResult Convert(ReadOnlySpan<byte> packfile, string? targetVersion = null, int pointerSize = 0)
    {
        var options = new JsonObject { ["pointer_size"] = pointerSize };
        if (targetVersion is not null) options["target_version"] = targetVersion;
        byte* bytes = null;
        byte* report = null;
        nuint size = 0;
        nuint reportSize = 0;
        fixed (byte* p = packfile) Call.Check(RadicleNative.HkxConvert(p, (nuint)packfile.Length, options.ToJsonString(), &bytes, &size, &report, &reportSize));
        return Take(bytes, size, report, reportSize);
    }

    public static string? ProbeVersion(ReadOnlySpan<byte> packfile)
    {
        byte* text = null;
        nuint size = 0;
        Status status;
        fixed (byte* p = packfile) status = RadicleNative.HkxProbeVersion(p, (nuint)packfile.Length, &text, &size);
        if (!Call.Found(status)) return null;
        return Call.TakeText(text, size);
    }

    private static HkxEditResult Take(byte* bytes, nuint size, byte* report, nuint reportSize)
    {
        byte[] data;
        try { data = Call.TakeBytes(bytes, size); }
        catch { Call.TakeBytes(report, reportSize); throw; }
        return new HkxEditResult(data, Call.TakeText(report, reportSize));
    }
}
