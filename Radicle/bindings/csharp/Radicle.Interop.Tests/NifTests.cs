using System;
using System.Collections.Generic;
using System.IO;
using System.Numerics;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using Radicle.Interop;
using Radicle.Interop.Native;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

using Vector3 = System.Numerics.Vector3;

public class NifTests
{
    [Fact]
    public void StudioWrappersSaveAndListASliderPreset()
    {
        var root = Directory.CreateTempSubdirectory("radicle_nif_studio_");
        try
        {
            var path = JsonSerializer.Serialize(Path.Combine(root.FullName, "presets", "Body.xml"));
            NifStudio.SliderPresetSave($"{{\"preset_path\":{path},\"preset\":\"Mine\",\"set\":\"Body\",\"size\":\"big\",\"sliders\":[{{\"name\":\"Lift\",\"weight\":0.5}}]}}");
            using var listed = JsonDocument.Parse(NifStudio.SliderPresetsList($"{{\"preset_path\":{path}}}"));
            Assert.Equal("Mine", listed.RootElement.GetProperty("presets")[0].GetProperty("name").GetString());
        }
        finally
        {
            root.Delete(recursive: true);
        }
    }

    [Fact]
    public void StudioWrappersReturnAnEditedNifAndReportNativeErrors()
    {
        var fixedNif = NifStudio.Fix(NifFixtures.FullNif());
        Assert.Single(NifFile.FromBytes(fixedNif).Shapes);
        var bad = Assert.Throws<RadicleException>(() => NifStudio.BlockOp(NifFixtures.FullNif(), "{\"op\":\"no_such_op\"}"));
        Assert.Equal(Status.InvalidArgument, bad.Status);
    }

    private static NifShape Shape()
    {
        var nif = NifFile.FromBytes(NifFixtures.FullNif());
        Assert.Single(nif.Shapes);
        return nif.Shapes[0];
    }

    [Fact]
    public void DecodesGeometryIntoManagedArrays()
    {
        var shape = Shape();
        Assert.Equal("shape", shape.Name);
        Assert.Equal(new[] { new Vector3(1, 2, 3), new Vector3(4, 5, 6) }, shape.Positions);
        Assert.Equal(new[] { new Vector2(0.5f, 0.25f), new Vector2(0.5f, 0.25f) }, shape.Uvs);
        Assert.Equal(new ushort[] { 0, 1, 1 }, shape.Triangles);
        Assert.Equal(2, shape.VertexCount);
        Assert.Equal(1, shape.TriangleCount);
        Assert.Equal(2, shape.SkinReference);
        Assert.Equal(4, shape.ShaderReference);
        Assert.Equal(-1, shape.AlphaReference);
    }

    [Fact]
    public void DecodesNormalsTangentsBitangentsAndColours()
    {
        var shape = Shape();
        var mid = 128.0f / 255.0f * 2.0f - 1.0f;
        Assert.Equal(2, shape.Normals.Length);
        Assert.Equal(new Vector3(1, -1, mid), shape.Normals[0]);
        Assert.Equal(new Vector3(-1, 1, mid), shape.Tangents[0]);
        Assert.Equal(new Vector3(0.5f, 0x11 / 255.0f * 2.0f - 1.0f, 0x22 / 255.0f * 2.0f - 1.0f), shape.Bitangents[0]);
        Assert.Equal(new Vector4(1, 0, 51.0f / 255.0f, 102.0f / 255.0f), shape.Colors[0]);
    }

    [Fact]
    public void DecodesMaterialPathAndTextureSlots()
    {
        var shape = Shape();
        Assert.Equal("materials\\body.bgsm", shape.Material);
        Assert.Equal(new[] { "textures\\body_d.dds", "textures\\body_n.dds" }, shape.Textures);
        Assert.Equal(string.Empty, shape.Warning);
    }

    [Fact]
    public void DecodesSkinWeightsBonesAndBindTransforms()
    {
        var shape = Shape();
        Assert.True(shape.IsSkinned);
        Assert.Equal(new[] { 1.0f, 0.5f, 0.25f, 0.0f, 1.0f, 0.5f, 0.25f, 0.0f }, shape.Weights);
        Assert.Equal(new byte[] { 0, 0, 0, 0, 0, 0, 0, 0 }, shape.BoneIndices);

        var bone = Assert.Single(shape.Bones);
        Assert.Equal("RootBone", bone.Name);
        Assert.Equal(new Vector3(1, 2, 3), bone.BoundsCenter);
        Assert.Equal(4.0f, bone.BoundsRadius);
        Assert.Equal(new float[] { 1, 2, 3, 4, 5, 6, 7, 8, 9 }, bone.Rotation);
        Assert.Equal(new Vector3(5, 6, 7), bone.Translation);
        Assert.Equal(2.0f, bone.Scale);

        var expected = new Matrix4x4(
            2, 4, 6, 0,
            8, 10, 12, 0,
            14, 16, 18, 0,
            5, 6, 7, 1);
        Assert.Equal(expected, bone.BindMatrix);
    }

    [Fact]
    public void DecodesTheComposedGlobalTransform()
    {
        var shape = Shape();
        Assert.Equal(new Vector3(7, 8, 9), shape.GlobalTranslation);
        Assert.Equal(new float[] { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, shape.GlobalRotation);
        Assert.Equal(1.0f, shape.GlobalScale);
    }

    [Fact]
    public void ExposesTheNodeTree()
    {
        var nif = NifFile.FromBytes(NifFixtures.NodeChainNif());
        Assert.Equal(2, nif.Nodes.Count);

        var root = nif.Nodes[0];
        Assert.Equal(0, root.Block);
        Assert.Equal("BSFadeNode", root.Type);
        Assert.Equal("Root", root.Name);
        Assert.True(root.IsRoot);
        Assert.Null(root.Parent);
        Assert.Equal(new[] { 1 }, root.ChildBlocks);
        Assert.Equal(new Vector3(1, 2, 3), root.Translation);
        Assert.Equal(2.0f, root.Scale);

        var chest = nif.Nodes[1];
        Assert.Equal("NiNode", chest.Type);
        Assert.Equal("Chest", chest.Name);
        Assert.Same(root, chest.Parent);
        Assert.Equal(0, chest.ParentIndex);
        Assert.Same(chest, Assert.Single(root.Children));
        Assert.Equal(3.0f, chest.Scale);

        Assert.Equal(new[] { 2 }, chest.ChildBlocks);
        Assert.Null(Assert.Single(chest.Children));

        var shape = Assert.Single(nif.Shapes);
        Assert.Equal(1, shape.ParentNodeIndex);
        Assert.Same(chest, shape.ParentNode);
        Assert.Same(root, shape.ParentNode!.Parent);
    }

    [Fact]
    public void ComposesTheNodeWorldMatrix()
    {
        var nif = NifFile.FromBytes(NifFixtures.NodeChainNif());
        var chest = nif.Nodes[1];
        var world = chest.WorldMatrix;
        Assert.Equal(-9.0f, Vector3.Transform(Vector3.Zero, world).X, 4);
        Assert.Equal(10.0f, Vector3.Transform(Vector3.Zero, world).Y, 4);
        Assert.Equal(15.0f, Vector3.Transform(Vector3.Zero, world).Z, 4);
        Assert.Equal(6.0f, Vector3.TransformNormal(Vector3.UnitX, world).Length(), 4);
    }

    [Fact]
    public void ComposesAVeryDeepChainWithoutRecursion()
    {
        var nif = NifFile.FromBytes(NifFixtures.DeepChainNif(10000));
        var world = nif.Nodes[^1].WorldMatrix;
        Assert.Equal(10000.0f, Vector3.Transform(Vector3.Zero, world).X, 1);
    }

    [Fact]
    public void RejectsANodeThatIsItsOwnParent()
    {
        var error = Assert.Throws<RadicleException>(() => NifFile.FromBytes(NifFixtures.SelfParentNif()));
        Assert.Contains("cycle", error.Message);
    }
    [Fact]
    public void ReportsABadShaderBlockAsAWarningAndKeepsTheGeometry()
    {
        var nif = NifFile.FromBytes(NifFixtures.BadShaderNif());
        var shape = Assert.Single(nif.Shapes);
        Assert.Equal(string.Empty, shape.Material);
        Assert.Empty(shape.Textures);
        Assert.Contains("texture set reference is out of range", shape.Warning);
        Assert.Single(shape.Positions);
        Assert.Equal(new ushort[] { 0, 0, 0 }, shape.Triangles);
        Assert.Equal(0, shape.ParentNodeIndex);
        Assert.Equal("Root", shape.ParentNode!.Name);
    }

    [Fact]
    public void DecodesCollisionBlobsWithTheirBlockTypeOwnerBodyAndTarget()
    {
        var nif = NifFile.FromBytes(NifFixtures.CollisionNif());
        var blob = Assert.Single(nif.Collisions);
        Assert.Equal(0, blob.Block);
        Assert.Equal("bhkPhysicsSystem", blob.Type);
        Assert.Equal(new byte[] { 0x57, 0xE0, 0xE0, 0x57, 0x10, 0xC0, 0xC0, 0x10 }, blob.Bytes);
        Assert.Equal(1, blob.OwnerBlock);
        Assert.Equal((ushort)0x0003, blob.Flags);
        Assert.Equal(0, blob.SystemRef);
        Assert.Equal(7U, blob.BodyId);
        Assert.Equal(2, blob.TargetBlock);
        Assert.Equal(0, blob.TargetNodeIndex);
        Assert.Equal("collision", blob.TargetNode!.Name);
    }

    [Fact]
    public void ReadsEachCollisionOwnersNodeChainWithoutTheRootInEngineAxesAndMetres()
    {
        var nif = NifFile.FromBytes(NifFixtures.OwnedChainCollisionNif());
        var blob = Assert.Single(nif.Collisions);
        Assert.Equal(2, blob.Owners.Count);

        var moved = blob.Owners[0].Transform;
        Assert.Equal(1f, moved.Translation.X, 4);
        Assert.Equal(3f, moved.Translation.Y, 4);
        Assert.Equal(-2f, moved.Translation.Z, 4);
        var expected = new float[] { 0, 0, 1, 0, 1, 0, -1, 0, 0 };
        for (var i = 0; i < expected.Length; ++i) Assert.Equal(expected[i], moved.Rotation[i], 5);
        Assert.Equal(2f, moved.Scale, 5);

        var atRoot = blob.Owners[1].Transform;
        Assert.Equal(new Radicle.Interop.Vector3(0, 0, 0), atRoot.Translation);
        Assert.Equal(new float[] { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, atRoot.Rotation);
        Assert.Equal(1f, atRoot.Scale);
    }

    [Fact]
    public void KeepsASystemWithoutAnObjectUnattributed()
    {
        var nif = NifFile.FromBytes(NifFixtures.UnownedCollisionNif());
        var blob = Assert.Single(nif.Collisions);
        Assert.Equal(-1, blob.OwnerBlock);
        Assert.Equal((ushort)0, blob.Flags);
        Assert.Equal(-1, blob.SystemRef);
        Assert.Equal(0U, blob.BodyId);
        Assert.Equal(-1, blob.TargetBlock);
        Assert.Equal(-1, blob.TargetNodeIndex);
        Assert.Null(blob.TargetNode);
    }

    [Fact]
    public void ReadsTheSegmentTableWithSubSegmentsStartsUserDataCutOffsetsAndSsfPath()
    {
        var nif = NifFile.FromBytes(NifFixtures.SegmentedNif());
        Assert.Equal(new[] { 1, 2 }, new[] { nif.Shapes[0].Block, nif.Shapes[1].Block });

        var table = nif.ReadSegments(nif.Shapes[0].Block)!;
        Assert.Equal(8U, table.Primitives);
        Assert.Equal(6U, table.TotalSegments);
        Assert.Equal(2, table.Segments.Length);
        Assert.Equal(new uint[] { 0, 4, 9 }, table.SegmentStarts);
        Assert.Equal("Data\\Fx.ssf", table.SsfFile);

        var first = table.Segments[0];
        Assert.Equal((0U, 4U, 0U), (first.StartIndex, first.Primitives, first.ParentArrayIndex));
        Assert.Equal(2, first.SubSegments.Length);
        Assert.Equal((0U, 1U, 0U, 0xDEADBEEFU),
            (first.SubSegments[0].StartIndex, first.SubSegments[0].Primitives, first.SubSegments[0].ParentArrayIndex,
                first.SubSegments[0].Unused));
        Assert.Equal((1U, 3U, 2U, 0U),
            (first.SubSegments[1].StartIndex, first.SubSegments[1].Primitives, first.SubSegments[1].ParentArrayIndex,
                first.SubSegments[1].Unused));
        var second = table.Segments[1];
        Assert.Equal((4U, 2U, 1U), (second.StartIndex, second.Primitives, second.ParentArrayIndex));
        Assert.Equal(4U, Assert.Single(second.SubSegments).StartIndex);

        Assert.Equal(5, table.UserData.Length);
        Assert.Equal((7U, 9U), (table.UserData[0].UserIndex, table.UserData[0].BoneId));
        Assert.Equal(new[] { 0.5f, 1.5f }, table.UserData[0].CutOffsets);
        Assert.Empty(table.UserData[1].CutOffsets);
        Assert.Equal((11U, 12U), (table.UserData[4].UserIndex, table.UserData[4].BoneId));
        Assert.Equal(new[] { 2.5f }, table.UserData[4].CutOffsets);
    }

    [Fact]
    public void AnswersNullForAShapeWithoutSegmentsAndRejectsBadBlocks()
    {
        var nif = NifFile.FromBytes(NifFixtures.SegmentedNif());
        Assert.Null(nif.ReadSegments(0));
        Assert.Null(nif.ReadSegments(2));
        var error = Assert.Throws<RadicleException>(() => nif.ReadSegments(3));
        Assert.Equal(Native.Status.InvalidArgument, error.Status);
        Assert.Throws<ArgumentOutOfRangeException>(() => nif.ReadSegments(-1));
    }

    [Fact]
    public void ReadsEveryLightingShaderFieldAndLeavesOtherTypeGroupsNull()
    {
        var nif = NifFile.FromBytes(NifFixtures.DistinctLightingShaderNif());
        var shader = nif.ReadLightingShader(0);
        Assert.Equal(0, shader.Block);
        Assert.Equal("fx", shader.Name);
        Assert.Equal(5U, shader.ShaderType);
        Assert.Equal((0x11U, 0x22U), (shader.Flags1, shader.Flags2));
        Assert.Equal(new Vector2(0.25f, 0.5f), shader.UvOffset);
        Assert.Equal(new Vector2(2, 3), shader.UvScale);
        Assert.Equal(-1, shader.TextureSetRef);
        Assert.Equal(0, shader.TextureCount);
        Assert.Equal(new Vector3(0.5f, 0.25f, 0.125f), shader.EmissiveColor);
        Assert.Equal(4.0f, shader.EmissiveMultiple);
        Assert.True(shader.HasRootMaterial);
        Assert.Equal("materials\\root.bgsm", shader.RootMaterial);
        Assert.Equal(3U, shader.TextureClamp);
        Assert.Equal((0.5f, 0.25f, 0.75f), (shader.Alpha, shader.RefractionStrength, shader.Smoothness));
        Assert.Equal(new Vector3(0.1f, 0.2f, 0.3f), shader.SpecularColor);
        Assert.Equal((0.875f, 0.125f), (shader.SpecularStrength, shader.SubsurfaceRolloff));
        Assert.Equal(float.MaxValue, shader.RimlightPower);
        Assert.Equal(2.5f, shader.Backlight);
        Assert.Equal(0.625f, shader.GrayscaleToPaletteScale);
        Assert.Equal(7.5f, shader.FresnelPower);
        Assert.Equal(new[] { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f }, shader.Wetness);
        Assert.Equal(new[] { 0.1f, 0.2f, 0.3f, 0.4f }, shader.SkinTint);
        Assert.Equal(16, shader.TailBytes);
        Assert.Null(shader.HairTint);
        Assert.Null(shader.Snow);
        Assert.Null(shader.ParallaxOcc);
        Assert.Null(shader.MultiLayerParallax);
        Assert.False(shader.HasEnvMap);
        Assert.False(shader.HasEye);
    }

    [Fact]
    public void ReadsTheLightingShaderAShapeReferencesAndRejectsOtherBlockTypes()
    {
        var nif = NifFile.FromBytes(NifFixtures.FullNif());
        var shape = Assert.Single(nif.Shapes);
        var shader = nif.ReadLightingShader(shape.ShaderReference);
        Assert.Equal(shape.ShaderReference, shader.Block);
        Assert.Equal("materials\\body.bgsm", shader.Name);
        Assert.Equal(shape.Material, shader.Name);
        Assert.Equal(2, shader.TextureCount);
        Assert.True(shader.HasEnvMap);
        Assert.Equal(1.0f, shader.EnvMapScale);
        Assert.Equal(0.0f, shader.Backlight);
        var error = Assert.Throws<RadicleException>(() => nif.ReadLightingShader(0));
        Assert.Equal(Native.Status.InvalidArgument, error.Status);
    }

    [Fact]
    public void ShaderFlagNamesHoldTheNativeTableInBitOrder()
    {
        var names = NifFile.ShaderFlagNames;
        Assert.Equal(64, names.Count);
        Assert.Equal("Specular", names[0]);
        Assert.Equal("Refraction_Writes_Depth", names[63]);
    }

    [Fact]
    public void ReadsLightDimmerColoursAndPointAttenuationInFileOrder()
    {
        var nif = NifFile.FromBytes(NifFixtures.LightNif());
        Assert.Equal(2, nif.Lights.Count);
        var point = nif.Lights[0];
        Assert.Equal("NiPointLight", point.Type);
        Assert.Equal(4.5f, point.Dimmer);
        Assert.Equal(new Vector3(0.1f, 0.2f, 0.3f), point.AmbientColor);
        Assert.Equal(new Vector3(0.4f, 0.5f, 0.6f), point.DiffuseColor);
        Assert.Equal(new Vector3(70, 80, 90), point.SpecularOrRadius);
        Assert.Equal(new Vector3(0.25f, 1.5f, 2.5f), point.Attenuation);
        var sun = nif.Lights[1];
        Assert.Equal(0.75f, sun.Dimmer);
        Assert.Equal(new Vector3(7, 8, 9), sun.SpecularOrRadius);
        Assert.Null(sun.Attenuation);
    }

    [Fact]
    public void ReadsTheAlphaPropertyBitFieldsAndTheNativeShapeCounts()
    {
        var nif = NifFile.FromBytes(NifFixtures.MeshMaterialNif(0x20D, 77));
        var shape = Assert.Single(nif.Shapes);
        Assert.Equal(3, shape.NativeVertexCount);
        Assert.Equal(shape.VertexCount, shape.NativeVertexCount);
        Assert.Empty(nif.Lights);
        var alpha = nif.ReadAlphaProperty(shape.AlphaReference);
        Assert.Equal(shape.AlphaReference, alpha.Block);
        Assert.Equal((ushort)0x20D, alpha.Flags);
        Assert.Equal((byte)77, alpha.Threshold);
        Assert.True(alpha.BlendEnabled);
        Assert.Equal((byte)6, alpha.SourceBlend);
        Assert.Equal((byte)0, alpha.DestinationBlend);
        Assert.True(alpha.TestEnabled);
        Assert.Equal((byte)0, alpha.TestFunction);
        Assert.Equal(Native.Status.InvalidArgument, Assert.Throws<RadicleException>(() => nif.ReadAlphaProperty(0)).Status);
    }

    private static void ReadEmpty() => NifFile.FromBytes(ReadOnlySpan<byte>.Empty);

    [Fact]
    public void RejectsEmptyAndMalformedInput()
    {
        Assert.Throws<ArgumentException>(ReadEmpty);
        var junk = new byte[64];
        var error = Assert.Throws<RadicleException>(() => NifFile.FromBytes(junk));
        Assert.Equal(Native.Status.ParseError, error.Status);
    }

    // Detects: an animation handle released before the last native read, so a use-after-dispose or a finalizer race reads freed animation data.
    [Fact]
    public void ADisposedAnimationRefusesFurtherReads()
    {
        var anim = NifAnimFile.FromBytes(NifFixtures.FullNif());
        anim.Dispose();
        anim.Dispose();
        Assert.Throws<ObjectDisposedException>(() => anim.Sequences);
        Assert.Throws<ObjectDisposedException>(() => anim.SequenceBlocks);
        Assert.Throws<ObjectDisposedException>(() => anim.Managers);
        Assert.Throws<ObjectDisposedException>(() => anim.Graphs);
        Assert.Throws<ObjectDisposedException>(() => anim.ReadTextKeys(0));
        Assert.Throws<ObjectDisposedException>(() => anim.ReadValueKeys(0));
        Assert.Throws<ObjectDisposedException>(() => anim.Evaluate(0, 0f));
    }

    // Detects: animation readers that invent sequences, managers or graphs for a NIF that carries no animation blocks.
    [Fact]
    public void ANifWithoutAnimationBlocksReadsNoSequencesManagersOrGraphs()
    {
        using var anim = NifAnimFile.FromBytes(NifFixtures.FullNif());
        Assert.Empty(anim.Sequences);
        Assert.Empty(anim.SequenceBlocks);
        Assert.Empty(anim.Managers);
        Assert.Empty(anim.Graphs);
    }

    [Fact]
    public void FileWrappersReadHashVerifyAndImportObjFiles()
    {
        using var temp = new TempDirectory();
        var nifPath = temp.Write("full.nif", NifFixtures.FullNif());
        var nif = NifFileOps.ReadFile(nifPath);
        Assert.Equal(1, nif.ShapeCount);
        Assert.Single(nif.ShapeNames);
        Assert.Equal("shape", nif.ShapeNames[0]);

        var hash = NifFileOps.FileSha256(nifPath);
        Assert.Equal(64, hash.Length);
        Assert.Equal(hash, NifFileOps.FileSha256(nifPath));

        var report = NifFileOps.VerifyFileText(nifPath);
        Assert.StartsWith("RESULT:", report.Text);

        var objPath = temp.Write("tri.obj", Encoding.UTF8.GetBytes("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"));
        var importedBytes = NifFileOps.ImportObjFile(objPath, "materials\\box.bgsm", fromBlender: false);
        Assert.NotEmpty(importedBytes);
        var imported = NifFile.FromBytes(importedBytes);
        Assert.Single(imported.Shapes);

        var missing = Path.Combine(temp.Path, "missing.nif");
        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => NifFileOps.ReadFile(missing)).Status);
        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => NifFileOps.FileSha256(missing)).Status);
        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => NifFileOps.ImportObjFile(missing)).Status);
        Assert.Throws<ArgumentException>(() => NifFileOps.ReadFile(string.Empty));
        Assert.Throws<ArgumentException>(() => NifFileOps.FileSha256(string.Empty));
        Assert.Throws<ArgumentException>(() => NifFileOps.VerifyFileText(string.Empty));
        Assert.Throws<ArgumentException>(() => NifFileOps.ImportObjFile(string.Empty));
    }
}

public class NifMeshTests
{
    private const float Units = 10f;
    private const ushort AdditiveBlendWithTest = 0x20D;

    private static string? LastError() => Marshal.PtrToStringUTF8(RadicleNative.LastError());

    [Fact]
    public void EmptyBytesAreRefusedBeforeCallingNative()
    {
        Assert.Throws<ArgumentException>(() => NifMesh.Read(ReadOnlySpan<byte>.Empty));
    }

    [Fact]
    public void BytesThatAreNotANifSurfaceAsAParseError()
    {
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => NifMesh.Read(new byte[64])).Status);
    }

    [Theory]
    [InlineData(-1f)]
    [InlineData(float.NaN)]
    [InlineData(float.PositiveInfinity)]
    public void AUnitScaleThatIsNotZeroOrFinitePositiveIsAnInvalidArgument(float units)
    {
        var error = Assert.Throws<RadicleException>(() => NifMesh.Read(NifFixtures.MeshMaterialNif(AdditiveBlendWithTest, 77), units));
        Assert.Equal(Status.InvalidArgument, error.Status);
    }

    [Fact]
    public unsafe void NullHandlesAndMissingOutputsAreInvalidArguments()
    {
        Mesh* mesh = (Mesh*)new IntPtr(1);
        Assert.Equal(Status.InvalidArgument, RadicleNative.NifMeshRead(IntPtr.Zero, null, &mesh));
        Assert.True(mesh == null);
        Assert.Equal(Status.InvalidArgument, RadicleNative.NifMeshRead(IntPtr.Zero, null, null));
        Assert.Contains("required", LastError());
        RadicleNative.NifMeshFree(null);
    }

    [Fact]
    public void AuditIsOffByDefaultAndReportsAFileWithTwoRootsWhenAsked()
    {
        var twoRoots = NifFixtures.MeshMaterialNif(AdditiveBlendWithTest, 77, secondRoot: true);
        Assert.Empty(NifMesh.Read(twoRoots, Units).AuditFindings);
        var audited = NifMesh.Read(twoRoots, Units, audit: true);
        var finding = Assert.Single(audited.AuditFindings, f => f.Rule == "nif_root_count");
        Assert.Equal("error", finding.Severity);
        Assert.Equal(-1, finding.Block);
        Assert.Single(audited.Parts);
    }

    [Fact]
    public void AFailedAuditIsOneSyntheticErrorFindingNotAnEmptyList()
    {
        var finding = Assert.Single(NifMesh.ReadAudit(IntPtr.Zero));
        Assert.Equal("error", finding.Severity);
        Assert.Equal("nif_audit_failed", finding.Rule);
        Assert.Equal(-1, finding.Block);
        Assert.Contains("required", finding.Message);
    }

    [Fact]
    public void ARigidShapeReadsInEngineAxesAndMetresWithEveryAttributeCopied()
    {
        var mesh = NifMesh.Read(NifFixtures.MeshMaterialNif(AdditiveBlendWithTest, 77), Units);
        var part = Assert.Single(mesh.Parts);
        Assert.Equal("fx", part.Name);
        Assert.Equal(3, part.VertexCount);
        Assert.Equal(new[] { 0.1f, 0.3f, -0.2f, 0.4f, 0.6f, -0.5f, 0.7f, 0.9f, -0.8f }, part.Positions, new FloatComparer());
        Assert.Equal(new uint[] { 0, 1, 2 }, part.Indices);
        Assert.Equal(9, part.Normals!.Length);
        Assert.Equal(12, part.Tangents!.Length);
        Assert.Equal(6, part.Uv0!.Length);
        Assert.Equal(12, part.Colors!.Length);
        Assert.Null(part.Uv1);
        Assert.Null(part.Skin);
        Assert.Equal(0, part.Material);
        Assert.True(Vector3.Distance(new Vector3(0.1f, 0.3f, -0.8f), part.BoundsMin) < 1e-5f);
        Assert.True(Vector3.Distance(new Vector3(0.7f, 0.9f, -0.2f), part.BoundsMax) < 1e-5f);
        Assert.Equal(string.Empty, part.Warning);
    }

    [Fact]
    public void ASegmentedShapeWhoseSubSegmentSlotsAreAllGoreCapSlotsIsFlaggedAsADismemberCap()
    {
        var part = Assert.Single(NifMesh.Read(NifFixtures.SegmentedMeshNif(new[] { 0, 2 }, new uint[] { 0, 0, 101, 100 })).Parts);
        Assert.True(part.DismemberCap);
    }

    [Fact]
    public void ASegmentedShapeWithABodySlotOrAMissingSlotRecordOrNoSegmentsIsNotACap()
    {
        Assert.False(Assert.Single(NifMesh.Read(NifFixtures.SegmentedMeshNif(new[] { 2 }, new uint[] { 0, 32, 33 })).Parts).DismemberCap);
        Assert.False(Assert.Single(NifMesh.Read(NifFixtures.SegmentedMeshNif(new[] { 2 }, new uint[] { 0, 100 })).Parts).DismemberCap);
        Assert.False(Assert.Single(NifMesh.Read(NifFixtures.SegmentedMeshNif(new[] { 0 }, new uint[] { 100 })).Parts).DismemberCap);
        Assert.False(Assert.Single(NifMesh.Read(NifFixtures.MeshMaterialNif(AdditiveBlendWithTest, 77), Units).Parts).DismemberCap);
    }

    [Theory]
    [InlineData(new[] { 1 }, new uint[] { 0, 99 }, false)]
    [InlineData(new[] { 1 }, new uint[] { 0, 102 }, true)]
    [InlineData(new[] { 1 }, new uint[] { 0, 103 }, false)]
    [InlineData(new[] { 1, 1 }, new uint[] { 0, 30, 0, 100 }, false)]
    [InlineData(new[] { 0, 0 }, new uint[] { 0, 0 }, false)]
    public void TheCapRangeIsTheThreeSlotsFromOneHundredAndEverySubSegmentMustBeInIt(int[] subCounts, uint[] slots, bool expected)
    {
        Assert.Equal(expected, NifDismemberCap.IsCap(subCounts, slots));
    }

    [Fact]
    public void TheWindingFlagReversesEveryTriangle()
    {
        var mesh = NifMesh.Read(NifFixtures.MeshMaterialNif(AdditiveBlendWithTest, 77), Units, flipWinding: true);
        Assert.Equal(new uint[] { 0, 2, 1 }, Assert.Single(mesh.Parts).Indices);
    }

    [Fact]
    public void ALightingMaterialCarriesTheRawShaderBlockValues()
    {
        var mesh = NifMesh.Read(NifFixtures.MeshMaterialNif(AdditiveBlendWithTest, 77), Units);
        var material = Assert.Single(mesh.Materials);
        Assert.Equal(NifMeshMaterialKind.Lighting, material.Kind);
        Assert.Equal("fx", material.Key);
        Assert.Equal("materials\\root.bgsm", material.RootMaterial);
        Assert.Equal(5U, material.ShaderType);
        Assert.Equal((0x11U, 0x22U), (material.ShaderFlags1, material.ShaderFlags2));
        Assert.Equal(3U, material.TextureClamp);
        Assert.True(material.Flags.Specular);
        Assert.True(material.Flags.PaletteColor);
        Assert.False(material.Flags.Hair);
        Assert.Equal(new Vector3(0.5f, 0.25f, 0.125f), material.EmissiveColor);
        Assert.Equal(4.0f, material.EmissiveMultiple);
        Assert.False(material.HasEnvMap);
        Assert.Equal(new Vector3(0.1f, 0.2f, 0.3f), material.SkinTint);
        Assert.Equal(0.4f, material.SkinTintAlpha);
        Assert.Equal(new Vector2(0.25f, 0.5f), material.UvOffset);
        Assert.Equal(new Vector2(2, 3), material.UvScale);

        var lighting = material.Lighting;
        Assert.Equal(0.75f, lighting.Glossiness);
        Assert.Equal(new Vector3(0.1f, 0.2f, 0.3f), lighting.SpecularColor);
        Assert.Equal(0.875f, lighting.SpecularStrength);
        Assert.Equal(0.5f, lighting.Alpha);
        Assert.Equal(7.5f, lighting.FresnelPower);
        Assert.Equal(0.125f, lighting.SubsurfaceRolloff);
        Assert.Equal(float.MaxValue, lighting.RimlightPower);
        Assert.True(lighting.HasBacklight);
        Assert.Equal(2.5f, lighting.BacklightPower);
        Assert.True(lighting.HasGrayscaleToPaletteScale);
        Assert.Equal(0.625f, lighting.GrayscaleToPaletteScale);
        Assert.Equal(default(NifMeshEffectValues), material.Effect);
    }

    [Fact]
    public void TheAlphaPropertyKeepsItsBlendFactorsAndThresholdForABlendedShape()
    {
        var mesh = NifMesh.Read(NifFixtures.MeshMaterialNif(AdditiveBlendWithTest, 77), Units);
        var material = Assert.Single(mesh.Materials);
        Assert.Equal(NifMeshAlphaMode.Blend, material.AlphaMode);
        Assert.Equal(new NifMeshAlphaProperty(true, 6, 0, 77), material.AlphaProperty);
    }

    [Fact]
    public void ATestOnlyAlphaPropertyIsAMaskWithTheCutoffOverTwoFiftyFive()
    {
        var mesh = NifMesh.Read(NifFixtures.MeshMaterialNif(0x200, 128), Units);
        var material = Assert.Single(mesh.Materials);
        Assert.Equal(NifMeshAlphaMode.Mask, material.AlphaMode);
        Assert.Equal(128f / 255f, material.AlphaCutoff, 1e-5f);
        Assert.Equal(new NifMeshAlphaProperty(true, 0, 0, 128), material.AlphaProperty);
    }

    [Fact]
    public void ANifWithoutShadersHasNoMaterialRows()
    {
        var mesh = NifMesh.Read(NifFixtures.NodeChainNif(), Units);
        Assert.Empty(mesh.Materials);
    }

    private sealed class FloatComparer : System.Collections.Generic.IEqualityComparer<float>
    {
        public bool Equals(float x, float y) => Math.Abs(x - y) < 1e-5f;

        public int GetHashCode(float value) => 0;
    }
}

public class MaterialFileTests
{
    private static byte[] BgemV2(string baseTexture)
    {
        using var stream = new MemoryStream();
        using (var writer = new BinaryWriter(stream, Encoding.ASCII, leaveOpen: true))
        {
            void Text(string text)
            {
                var bytes = Encoding.ASCII.GetBytes(text + "\0");
                writer.Write((uint)bytes.Length);
                writer.Write(bytes);
            }

            writer.Write(0x4D454742u);
            writer.Write(2u);
            writer.Write(0u);
            for (var i = 0; i < 4; ++i) writer.Write(0f);
            writer.Write(1f);
            writer.Write((byte)0);
            writer.Write(0u);
            writer.Write(0u);
            writer.Write((byte)0);
            for (var i = 0; i < 11; ++i) writer.Write(false);
            writer.Write(0f);
            writer.Write(false);
            writer.Write(0f);
            writer.Write(false);

            Text(baseTexture);
            Text("Textures\\grey.dds");
            Text("Textures\\env.dds");
            Text("Textures\\normal.dds");
            writer.Write(0u);

            for (var i = 0; i < 6; ++i) writer.Write(false);
            for (var i = 0; i < 3; ++i) writer.Write(1f);
            writer.Write(1f);
            for (var i = 0; i < 4; ++i) writer.Write(0f);
            writer.Write(0.5f);
            writer.Write((byte)7);
            writer.Write(0.25f);
        }
        return stream.ToArray();
    }

    [Fact]
    public void BgemV2RoundTripsAndKeepsAnEditedBaseTexture()
    {
        var bytes = BgemV2("Textures\\old.dds");
        using var material = MaterialFile.FromBytes(bytes);
        Assert.Equal(MaterialFormat.Bgem, material.Format);
        Assert.Equal(2u, material.Version);
        Assert.Equal(bytes, material.ToBytes());
        Assert.Equal("Textures\\old.dds", material.GetText("BaseTexture"));
        Assert.Contains(material.Fields, field => field.Name == "BaseTexture" && field.Type == MaterialFieldType.String);

        material.SetText("BaseTexture", "Textures\\new.dds");
        var edited = material.ToBytes();
        using var reread = MaterialFile.FromBytes(edited);
        Assert.Equal(MaterialFormat.Bgem, reread.Format);
        Assert.Equal("Textures\\new.dds", reread.GetText("BaseTexture"));
        Assert.Equal(bytes.Length, edited.Length);
    }

    [Fact]
    public void ADisposedMaterialRefusesFurtherWork()
    {
        var material = MaterialFile.FromBytes(BgemV2("Textures\\old.dds"));
        material.Dispose();
        material.Dispose();
        Assert.Throws<ObjectDisposedException>(() => material.ToBytes());
        Assert.Throws<ObjectDisposedException>(() => material.GetText("BaseTexture"));
        Assert.Throws<ObjectDisposedException>(() => material.SetF32("SpecularScale", 0.5f));
    }
}

public class MaterialSwapTests
{
    [Fact]
    public void ReadsSwapsAndTheModelColorRemappingIndex()
    {
        using var temp = new TempDirectory();
        var plugin = temp.Write("Swaps.esm", Build(0x1, Array.Empty<string>(),
            Top("MSWP", new Rec("MSWP", 0x800, new[] { ("BNAM", Z(@"Props\Box.BGSM")), ("SNAM", Z(@"Props\BoxRust.BGSM")), ("CNAM", F32(0.5f)) })),
            Top("STAT",
                new Rec("STAT", 0x810, new[] { ("MODL", Z(@"Props\Box.nif")), ("MODC", F32(0.25f)), ("MODS", U32(0x800)) }),
                new Rec("STAT", 0x811, new[] { ("MODL", Z(@"Props\Box.nif")) }))));
        using var env = RadicleEnvironment.Load(new[] { plugin });
        FormKey K(uint id) => new("Swaps.esm", id);

        var swap = Assert.Single(env.MaterialSwap(env.Winner(K(0x800))!.Value));
        Assert.Equal(new MaterialSubstitution(@"Props\Box.BGSM", @"Props\BoxRust.BGSM", 0.5f), swap);
        var swapped = env.Winner(K(0x810))!.Value;
        Assert.Equal(K(0x800), env.PrimaryModelMaterialSwap(swapped));
        Assert.Equal(0.25f, env.PrimaryModelColorRemappingIndex(swapped));
        Assert.Null(env.PrimaryModelColorRemappingIndex(env.Winner(K(0x811))!.Value));
    }

    private const ushort BlendSourceAlpha = 0xED;
    private const ushort TestGreater = 0x1200;

    [Fact]
    public void ResolveMaterialCarriesTheNifShaderAlphaAndWarningsAcrossTheAbi()
    {
        using var temp = new TempDirectory();
        using var assets = AssetResolver.OpenRoots(new[] { temp.Path }, Array.Empty<string>());
        var nif = NifFile.FromBytes(NifFixtures.MeshMaterialNif(BlendSourceAlpha, 77));

        var resolved = nif.ResolveMaterial(0, assets);

        Assert.Equal(ResolvedMaterialSource.NifOnly, resolved.Source);
        Assert.Equal(ResolvedAlphaMode.Blend, resolved.AlphaMode);
        Assert.Equal((byte)6, resolved.BlendSrc);
        Assert.Equal((byte)7, resolved.BlendDst);
        Assert.Equal((0.25f, 0.5f), resolved.UvOffset);
        Assert.Equal((2.0f, 3.0f), resolved.UvScale);
        Assert.Equal(10, resolved.Textures.Count);
        Assert.False(resolved.Swapped);
        Assert.NotNull(resolved.Warnings);
    }

    [Fact]
    public void ResolveMaterialReportsAlphaTestAndIgnoresAUnrelatedSwap()
    {
        using var temp = new TempDirectory();
        using var assets = AssetResolver.OpenRoots(new[] { temp.Path }, Array.Empty<string>());
        var nif = NifFile.FromBytes(NifFixtures.MeshMaterialNif(TestGreater, 77));
        var swap = new List<MaterialSubstitution> { new(@"Props\Other.BGSM", @"Props\OtherRust.BGSM", 0.5f) };

        var resolved = nif.ResolveMaterial(0, assets, swap);

        Assert.Equal(ResolvedAlphaMode.Test, resolved.AlphaMode);
        Assert.Equal((byte)77, resolved.AlphaThreshold);
        Assert.False(resolved.Swapped);
        Assert.Null(resolved.ColorRemappingIndex);
        Assert.Throws<ArgumentOutOfRangeException>(() => nif.ResolveMaterial(-1, assets));
        Assert.Throws<RadicleException>(() => nif.ResolveMaterial(9, assets));
    }
}

public class NifSkinEditsTests
{
    [Fact]
    public void ReadsValidationInfluencesAndBoneVertices()
    {
        var bytes = NifFixtures.FullNif();
        var validation = NifSkinEdits.Validate(bytes, 1);
        Assert.Equal(1, validation.Bones);
        Assert.Equal(validation.Findings.Length, validation.Errors + validation.Warnings);

        var influences = NifSkinEdits.VertexInfluences(bytes, 1, 0);
        Assert.NotEmpty(influences);
        Assert.All(influences, influence => Assert.Equal(0, influence.Bone));

        var moved = NifSkinEdits.BoneVertices(bytes, 1, 0);
        Assert.Equal(new uint[] { 0, 1 }, moved.Vertices);
        Assert.True(moved.Weight > 0);
    }

    [Fact]
    public void CopyBoneReturnsTheEditedFileAndRefusalsSurfaceAsInvalidArguments()
    {
        var bytes = NifFixtures.FullNif(2);
        var edit = NifSkinEdits.CopyBone(bytes, 1, 0, 1);
        Assert.Equal(2, edit.VerticesChanged);
        Assert.Empty(edit.Skipped);
        Assert.All(NifSkinEdits.VertexInfluences(edit.Bytes, 1, 0), influence => Assert.Equal(1, influence.Bone));

        var copy = Assert.Throws<RadicleException>(() => NifSkinEdits.CopyBone(bytes, 1, 0, 0));
        Assert.Equal(Status.InvalidArgument, copy.Status);
        var mirror = Assert.Throws<RadicleException>(() => NifSkinEdits.MirrorWeights(bytes, 1, 3, true, 0.001f));
        Assert.Equal(Status.InvalidArgument, mirror.Status);
    }

    [Fact]
    public void WritesUvsAndListsTheFileChecks()
    {
        var uvs = new[] { new Vector2(0.25f, 0.75f), new Vector2(0.75f, 0.25f) };
        var edited = NifSkinEdits.WriteUvs(NifFixtures.FullNif(), 1, 0, uvs);
        Assert.Equal(0.25f, NifFile.FromBytes(edited).Shapes[0].Uvs[0].X, 3);

        var path = Path.GetTempFileName();
        try
        {
            File.WriteAllBytes(path, edited);
            var checks = NifSkinEdits.VerifyFile(path);
            Assert.NotEmpty(checks);
            Assert.All(checks, check => Assert.NotEmpty(check.Name));
        }
        finally
        {
            File.Delete(path);
        }

        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => NifSkinEdits.VerifyFile(Path.GetTempPath())).Status);
    }
}
