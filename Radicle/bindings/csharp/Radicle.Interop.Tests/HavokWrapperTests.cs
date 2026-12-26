using System;
using System.Collections.Generic;
using System.Text;
using Radicle.Interop;
using Radicle.Interop.Native;
using Xunit;

namespace Radicle.Interop.Tests;

public sealed class ClothProfileTests
{
    [Fact]
    public void PathForOutfitRejectsNullAndResolvesClothProfilePath()
    {
        Assert.Throws<ArgumentNullException>(() => ClothProfile.PathForOutfit(null!));
        Assert.Equal(@"meshes\clothes\coat.sclp", ClothProfile.PathForOutfit(@"meshes\clothes\coat.nif"));
    }

    [Fact]
    public void ParseReadBoundsSerializeAndDispose()
    {
        Assert.Throws<ArgumentNullException>(() => ClothProfile.Parse(null!));
        Assert.Throws<RadicleException>(() => ClothProfile.Parse("{ not valid json"));

        const string json = """[{"Name":"COM","Scale":{"x":1.0,"y":1.0,"z":1.0}},{"Name":"Pelvis","Scale":{"x":1.25,"y":0.75,"z":1.5}}]""";
        using var profile = ClothProfile.Parse(json);
        Assert.Equal(2, profile.BoneCount);

        var first = profile.ReadBone(0);
        Assert.Equal(new ClothProfileBone("COM", 1.0, 1.0, 1.0), first);
        var second = profile.ReadBone(1);
        Assert.Equal(new ClothProfileBone("Pelvis", 1.25, 0.75, 1.5), second);

        var all = profile.ReadBones();
        Assert.Equal(new[] { first, second }, all);
        Assert.Throws<ArgumentOutOfRangeException>(() => profile.ReadBone(-1));
        Assert.Throws<ArgumentOutOfRangeException>(() => profile.ReadBone(2));

        using var reparsed = ClothProfile.Parse(profile.Serialize());
        Assert.Equal(all, reparsed.ReadBones());

        profile.Dispose();
        Assert.Throws<ObjectDisposedException>(() => _ = profile.BoneCount);
        Assert.Throws<ObjectDisposedException>(() => profile.ReadBone(0));
        Assert.Throws<ObjectDisposedException>(() => profile.ReadBones());
        Assert.Throws<ObjectDisposedException>(() => profile.Serialize());
    }
}

public sealed class BsxFlagsTests
{
    [Fact]
    public void EnumValuesMatchExpectedBits()
    {
        Assert.Equal(0u, (uint)BsxFlags.None);
        Assert.Equal(1u << 0, (uint)BsxFlags.Animated);
        Assert.Equal(1u << 1, (uint)BsxFlags.Havok);
        Assert.Equal(1u << 4, (uint)BsxFlags.Addon);
        Assert.Equal(1u << 5, (uint)BsxFlags.EditorMarker);
        Assert.Equal(1u << 12, (uint)BsxFlags.Breakable);
        Assert.Equal(1u << 13, (uint)BsxFlags.SearchedBreakable);
        Assert.Equal(1u << 14, (uint)BsxFlags.Conveyor);
        Assert.Equal(1u << 15, (uint)BsxFlags.SearchedConveyor);
    }

    [Fact]
    public void ReadBsxFlagsValidatesArguments()
    {
        Assert.Throws<ArgumentException>(() => NifExtraData.ReadBsxFlags(ReadOnlySpan<byte>.Empty, 0));
        Assert.Throws<ArgumentOutOfRangeException>(() => NifExtraData.ReadBsxFlags(new byte[] { 1 }, -1));
    }

    [Fact]
    public void ReadBsxFlagsDecodesSyntheticNifBlockAndRefusesWrongType()
    {
        const BsxFlags expected = BsxFlags.Animated | BsxFlags.Havok | BsxFlags.Breakable;
        var nif = BuildBsxFlagsNif((uint)expected);
        Assert.Equal(expected, NifExtraData.ReadBsxFlags(nif, 1));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => NifExtraData.ReadBsxFlags(nif, 0)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => NifExtraData.ReadBsxFlags(nif, 2)).Status);
    }

    private static byte[] BuildBsxFlagsNif(uint flags)
    {
        var bsx = new List<byte>();
        bsx.AddRange(BitConverter.GetBytes(0));
        bsx.AddRange(BitConverter.GetBytes(flags));

        var node = new List<byte>();
        node.AddRange(BitConverter.GetBytes(1));
        node.AddRange(BitConverter.GetBytes(1u));
        node.AddRange(BitConverter.GetBytes(1));
        node.AddRange(BitConverter.GetBytes(-1));
        node.AddRange(BitConverter.GetBytes(0u));
        foreach (var v in new float[] { 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1 }) node.AddRange(BitConverter.GetBytes(v));
        node.AddRange(BitConverter.GetBytes(-1));
        node.AddRange(BitConverter.GetBytes(0u));

        var blocks = new (string Type, byte[] Data)[] { ("NiNode", node.ToArray()), ("BSXFlags", bsx.ToArray()) };
        var strings = new[] { "BSX", "Root" };
        var o = new List<byte>();
        o.AddRange(Encoding.ASCII.GetBytes("Gamebryo File Format, Version 20.2.0.7\n"));
        o.AddRange(BitConverter.GetBytes(0x14020007u));
        o.Add(1);
        o.AddRange(BitConverter.GetBytes(12u));
        o.AddRange(BitConverter.GetBytes((uint)blocks.Length));
        o.AddRange(BitConverter.GetBytes(130u));
        for (var i = 0; i < 4; ++i) o.Add(0);
        o.AddRange(BitConverter.GetBytes((ushort)blocks.Length));
        foreach (var (t, _) in blocks) { o.AddRange(BitConverter.GetBytes((uint)t.Length)); o.AddRange(Encoding.ASCII.GetBytes(t)); }
        for (ushort i = 0; i < blocks.Length; ++i) o.AddRange(BitConverter.GetBytes(i));
        foreach (var (_, d) in blocks) o.AddRange(BitConverter.GetBytes((uint)d.Length));
        o.AddRange(BitConverter.GetBytes((uint)strings.Length));
        o.AddRange(BitConverter.GetBytes(4u));
        foreach (var s in strings) { o.AddRange(BitConverter.GetBytes((uint)s.Length)); o.AddRange(Encoding.ASCII.GetBytes(s)); }
        o.AddRange(BitConverter.GetBytes(0u));
        foreach (var (_, d) in blocks) o.AddRange(d);
        o.AddRange(BitConverter.GetBytes(1u));
        o.AddRange(BitConverter.GetBytes(0));
        return o.ToArray();
    }
}

public sealed class HkxEditDtoTests
{
    [Fact]
    public void ParseRagdollJsonDeserializesFullLoadedDocument()
    {
        const string json = """
        {"status":"ok","status_label":"OK","headline":"Ragdoll ready","hint":"","findings":[{"severity":"info","message":"loaded","hint":"none"}],"file_version":11,"pointer_size":8,"failing_stage":"","body_count":2,"usable_bodies":2,"skipped_bodies":0,"skipped_constraints":0,"shape_count":1,"constraint_count":1,"mappings":1,"class_counts":{"hknpRagdollData":1,"hkaSkeleton":2},"loaded":true,"read_status":"ok","measures_error":null,"shapes":[{"id":10,"kind":"capsule","radius":0.12,"half_extents":[0.1,0.2,0.3],"children":[],"vertex_count":16,"face_count":8}],"bodies":[{"id":0,"name":"Pelvis","shape_id":10,"bone_index":1,"mass":12.5,"center_of_mass":[0,0,0.9],"position":[0,0,1],"rotation":[0,0,0,1]}],"constraints":[{"id":3,"kind":"ragdoll","body_a":0,"body_b":1,"min_angle":-0.5,"max_angle":0.5,"twist_min_angle":-0.4,"twist_max_angle":0.4,"cone_max_angle":0.9,"plane_min_angle":-0.3,"plane_max_angle":0.3,"friction":0.25,"cone_angle_mode":1,"plane_angle_mode":2,"has_preview_limits":true,"frame_a":{"pivot":[0,0.1,0.2],"axes":[[1,0,0],[0,1,0],[0,0,1]],"world_pivot":[0,0.1,1.2],"world_axes":[[1,0,0],[0,1,0],[0,0,1]]},"frame_b":null,"twist_axis":0,"twist_ref_axis":1,"cone_twist_axis":0,"cone_ref_axis":2,"limit_axis":1}],"bone_bindings":[{"bone_index":1,"body_id":0}],"capsules":[{"shape":10,"a":[0,0,-0.2],"b":[0,0,0.2],"radius":0.12,"editable":true,"reason":""}],"materials":[{"material":20,"dynamic_friction":0.5,"static_friction":0.6,"restitution":0.1,"shared":true}],"mapping_total":1,"skeleton":{"name":"Ragdoll","bone_count":20},"animation_skeleton":{"name":"Anim","bone_count":120},"validation":[{"level":"warning","where":"body 0","message":"check mass"}]}
        """;
        var dto = HkxEdit.ParseRagdollJson(json);
        Assert.True(dto.Loaded);
        Assert.Equal("ok", dto.Status);
        Assert.Equal(11, dto.FileVersion);
        Assert.Equal(8, dto.PointerSize);
        Assert.Equal(2, dto.ClassCounts["hkaSkeleton"]);
        Assert.Equal("info", Assert.Single(dto.Findings).Severity);
        var shape = Assert.Single(dto.Shapes!);
        Assert.Equal((10, "capsule", 0.12f, 16, 8), (shape.Id, shape.Kind, shape.Radius, shape.VertexCount, shape.FaceCount));
        var body = Assert.Single(dto.Bodies!);
        Assert.Equal(("Pelvis", 12.5f), (body.Name, body.Mass));
        var c = Assert.Single(dto.Constraints!);
        Assert.Equal(("ragdoll", -0.4f, 0.9f, -0.3f, 0.25f, 1, 2, true), (c.Kind, c.TwistMinAngle, c.ConeMaxAngle, c.PlaneMinAngle, c.Friction, c.ConeAngleMode, c.PlaneAngleMode, c.HasPreviewLimits));
        Assert.Equal(0.2f, c.FrameA!.Pivot[2]);
        Assert.Null(c.FrameB);
        Assert.Single(dto.BoneBindings!);
        Assert.True(Assert.Single(dto.Capsules!).Editable);
        Assert.True(Assert.Single(dto.Materials!).Shared);
        Assert.Equal((1, "Ragdoll", 120, "warning"), (dto.MappingTotal, dto.Skeleton!.Name, dto.AnimationSkeleton!.BoneCount, Assert.Single(dto.Validation!).Level));
    }

    [Fact]
    public void ParseRagdollJsonHandlesUnloadedReportAndNullInput()
    {
        Assert.Throws<ArgumentNullException>(() => HkxEdit.ParseRagdollJson(null!));
        const string json = """{"status":"parse_error","status_label":"Parse error","headline":"Not a packfile","hint":"Use a valid HKX","findings":[],"file_version":null,"pointer_size":null,"failing_stage":"header","body_count":0,"usable_bodies":0,"skipped_bodies":0,"skipped_constraints":0,"shape_count":0,"constraint_count":0,"mappings":0,"class_counts":{},"loaded":false,"read_status":"parse_error"}""";
        var dto = HkxEdit.ParseRagdollJson(json);
        Assert.False(dto.Loaded);
        Assert.Equal("header", dto.FailingStage);
        Assert.Null(dto.Shapes);
        Assert.Null(dto.Bodies);
        Assert.Null(dto.Constraints);
    }

    [Fact]
    public void ParseMappersJsonDeserializesFullDocumentAndNullInput()
    {
        Assert.Throws<ArgumentNullException>(() => HkxEdit.ParseMappersJson(null!));
        const string json = """{"mapper_count":1,"recompute":true,"source_sha256":"deadbeef","mappers":[{"object_index":7,"skeleton_a":{"name":"Anim","bone_count":10},"skeleton_b":{"name":"Ragdoll","bone_count":5},"mapping_type":0,"keep_unmapped_local":true,"unmapped_bones":[3,4],"extracted_motion":{"translation":[null,0,0],"rotation":[0,0,0,null],"scale":[1,null,1]},"rows":[{"bone_a":1,"bone_b":2,"bone_a_name":"COM","bone_b_name":"Pelvis","transform":{"translation":[0,1,2],"rotation":[0,0,0,1],"scale":[1,1,1]},"recomputed":{"translation":[0,1,2],"rotation":[0,0,0,1],"scale":[1,1,1]},"translation_delta":0.01,"rotation_delta":0.02},{"bone_a":2,"bone_b":3,"bone_a_name":"Spine","bone_b_name":"Torso","transform":{"translation":[0,0,0],"rotation":[0,0,0,1],"scale":[1,1,1]},"recompute_error":"missing reference pose"}],"chains":[{"start_bone_a":1,"end_bone_a":4,"start_bone_b":0,"end_bone_b":2,"start_a_from_b":{"translation":[0,null,0],"rotation":[0,0,0,1],"scale":[1,1,1]},"end_a_from_b":{"translation":[0,0,1],"rotation":[0,0,0,1],"scale":[1,1,null]}}],"row_total":2,"chain_total":1}]}""";
        var dto = HkxEdit.ParseMappersJson(json);
        Assert.Equal((1, true, "deadbeef"), (dto.MapperCount, dto.Recompute, dto.SourceSha256));
        var m = Assert.Single(dto.Mappers);
        Assert.Equal((7, "Anim", 5, true, 2, 1), (m.ObjectIndex, m.SkeletonA.Name, m.SkeletonB.BoneCount, m.KeepUnmappedLocal, m.RowTotal, m.ChainTotal));
        Assert.Equal(new short[] { 3, 4 }, m.UnmappedBones);
        Assert.Null(m.ExtractedMotion.Translation[0]);
        Assert.Null(m.ExtractedMotion.Rotation[3]);
        Assert.Null(m.ExtractedMotion.Scale[1]);
        Assert.Equal(("COM", 0.01f), (m.Rows[0].BoneAName, m.Rows[0].TranslationDelta));
        Assert.Equal(1f, m.Rows[0].Transform.Translation[1]);
        Assert.NotNull(m.Rows[0].Recomputed);
        Assert.Equal("missing reference pose", m.Rows[1].RecomputeError);
        Assert.Null(m.Chains[0].StartAFromB.Translation[1]);
        Assert.Null(m.Chains[0].EndAFromB.Scale[2]);
        Assert.Equal((short)4, m.Chains[0].EndBoneA);
    }

    [Fact]
    public void ParseRagdollJsonAllowsNullElementsForNonFiniteBodyVectors()
    {
        const string json = """{"status":"ok","status_label":"OK","headline":"Ragdoll ready","hint":"","findings":[],"file_version":11,"pointer_size":8,"failing_stage":"","body_count":1,"usable_bodies":1,"skipped_bodies":0,"skipped_constraints":0,"shape_count":1,"constraint_count":0,"mappings":0,"class_counts":{"hknpRagdollData":1},"loaded":true,"read_status":"ok","measures_error":null,"shapes":[{"id":10,"kind":"capsule","radius":null,"half_extents":[null,0.2,0.3],"children":[],"vertex_count":0,"face_count":0}],"bodies":[{"id":0,"name":"Pelvis","shape_id":10,"bone_index":0,"mass":null,"center_of_mass":[0,null,0],"position":[null,0,0],"rotation":[0,0,0,null]}],"constraints":[{"id":1,"kind":"hinge","body_a":0,"body_b":0,"min_angle":null,"max_angle":null,"twist_min_angle":null,"twist_max_angle":null,"cone_max_angle":null,"plane_min_angle":null,"plane_max_angle":null,"friction":null,"cone_angle_mode":null,"plane_angle_mode":null,"has_preview_limits":false,"frame_a":null,"frame_b":null,"twist_axis":0,"twist_ref_axis":1,"cone_twist_axis":0,"cone_ref_axis":0,"limit_axis":0}],"bone_bindings":[],"capsules":[{"shape":10,"a":[null,0,0],"b":[0,null,0],"radius":null,"editable":false,"reason":"non-finite endpoint"}],"materials":[{"material":20,"dynamic_friction":null,"static_friction":null,"restitution":null,"shared":false}],"mapping_total":0,"skeleton":null,"animation_skeleton":null,"validation":[{"level":"error","where":"body 0","message":"non-finite position"}]}""";
        var dto = HkxEdit.ParseRagdollJson(json);
        Assert.True(dto.Loaded);
        var body = Assert.Single(dto.Bodies!);
        Assert.Null(body.Mass);
        Assert.Null(body.Position[0]);
        Assert.Equal(0f, body.Position[1]);
        Assert.Equal(0f, body.Position[2]);
        Assert.Null(body.CenterOfMass[1]);
        Assert.Null(body.Rotation[3]);
        var shape = Assert.Single(dto.Shapes!);
        Assert.Null(shape.Radius);
        Assert.Null(shape.HalfExtents[0]);
        var c = Assert.Single(dto.Constraints!);
        Assert.Equal((null, null), (c.MinAngle, c.MaxAngle));
        var cap = Assert.Single(dto.Capsules!);
        Assert.Equal((null, null, null), (cap.Radius, cap.A[0], cap.B[1]));
        var mat = Assert.Single(dto.Materials!);
        Assert.Equal((null, null, null), (mat.DynamicFriction, mat.StaticFriction, mat.Restitution));
        var finding = Assert.Single(dto.Validation!);
        Assert.Equal(("error", "non-finite position"), (finding.Level, finding.Message));
    }

    [Fact]
    public void ReadRagdollParsesNativeErrorReportForInvalidBytes()
    {
        var dto = HkxEdit.ReadRagdoll(new byte[64]);
        Assert.False(dto.Loaded);
        Assert.NotNull(dto.Status);
    }
}
