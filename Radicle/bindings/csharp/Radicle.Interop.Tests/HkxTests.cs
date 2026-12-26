using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System;
using Radicle.Interop.Native;
using Radicle.Interop;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public class HkxTests
{
    [Fact]
    public void BytesThatAreNotAPackfileSurfaceAsAParseErrorFromTheNativeReader()
    {
        var error = Assert.Throws<RadicleException>(() => HkxFile.FromBytes(new byte[64]));
        Assert.Equal(Status.ParseError, error.Status);
    }

    [Fact]
    public void EmptyBytesAreRefusedBeforeCallingNative()
    {
        Assert.Throws<ArgumentException>(() => HkxFile.FromBytes(ReadOnlySpan<byte>.Empty));
    }

    [Fact]
    public void AFlatTerrainCollisionPayloadReadsAsHeightsWithoutMaterials()
    {
        var bytes = new List<byte> { 0x1E, 0x0D, 0xB0, 0xCA, 0xCE, 0xFA, 0x11, 0xD0 };
        void Number(int value)
        {
            var rest = value >> 6;
            bytes.Add((byte)(((value & 0x3F) << 1) | (rest != 0 ? 0x80 : 0)));
            while (rest != 0)
            {
                var next = rest & 0x7F;
                rest >>= 7;
                bytes.Add((byte)(next | (rest != 0 ? 0x80 : 0)));
            }
        }
        void Text(string value)
        {
            Number(value.Length);
            bytes.AddRange(Encoding.ASCII.GetBytes(value));
        }
        Number(1);
        Number(5);
        Text("hk_2014.1.0-r1");
        bytes.AddRange(new byte[] { 0x15, 0, 0, 0 });
        Number(2);
        Text("hknpCompressedHeightFieldShape");
        Number(0);
        Number(0);
        Number(4);
        foreach (var (name, kind) in new[] { ("intSizeX", 2), ("intSizeZ", 2), ("storage", 0x12), ("offset", 3) })
        {
            Text(name);
            Number(kind);
        }
        Number(4);
        Number(1);
        bytes.Add(0x0F);
        Number(32);
        Number(32);
        Number(33 * 33);
        Number(4);
        for (var sample = 0; sample < 33 * 33; ++sample) Number(0);
        bytes.AddRange(BitConverter.GetBytes(768f));
        Number(7);

        var terrain = HkxFile.ReadTerrainCollision(bytes.ToArray());

        Assert.Equal(33 * 33, terrain.Heights.Length);
        Assert.All(terrain.Heights, height => Assert.Equal(768f, height));
        Assert.Empty(terrain.MaterialCrcs);
        var error = Assert.Throws<RadicleException>(() => HkxFile.ReadTerrainCollision(new byte[64]));
        Assert.Equal(Status.ParseError, error.Status);
    }
}

public class HkxPlainTests
{
    private static string? LastError() => Marshal.PtrToStringUTF8(RadicleNative.LastError());

    [Fact]
    public void EmptyBytesAreRefusedBeforeCallingNative()
    {
        Assert.Throws<ArgumentException>(() => HkxPlain.SkeletonRest(ReadOnlySpan<byte>.Empty));
        Assert.Throws<ArgumentException>(() => HkxPlain.Sample(ReadOnlySpan<byte>.Empty, new byte[64]));
        Assert.Throws<ArgumentException>(() => HkxPlain.ClipRoles(ReadOnlySpan<byte>.Empty));
    }

    [Fact]
    public void BytesThatAreNotAPackfileSurfaceAsAParseError()
    {
        var junk = new byte[64];
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => HkxPlain.SkeletonRest(junk)).Status);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => HkxPlain.Sample(junk, junk)).Status);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => HkxPlain.ClipRoles(junk, "animations", "1hm")).Status);
    }

    [Theory]
    [InlineData(-1f)]
    [InlineData(241f)]
    [InlineData(float.NaN)]
    [InlineData(float.PositiveInfinity)]
    [InlineData(float.NegativeInfinity)]
    public unsafe void ARateOutsideZeroToTheCapIsRejectedBeforeAnyHandleIsRead(float rate)
    {
        IntPtr sampled = new IntPtr(1);
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxPlainClipSample(IntPtr.Zero, IntPtr.Zero, rate, 0, &sampled));
        Assert.Equal(IntPtr.Zero, sampled);
        Assert.Contains("rate", LastError());
    }

    [Theory]
    [InlineData(-1)]
    [InlineData(2)]
    public unsafe void ALoopFlagThatIsNotZeroOrOneIsRejected(int loop)
    {
        IntPtr sampled = new IntPtr(1);
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxPlainClipSample(IntPtr.Zero, IntPtr.Zero, 30f, loop, &sampled));
        Assert.Equal(IntPtr.Zero, sampled);
        Assert.Contains("loop", LastError());
    }

    [Fact]
    public unsafe void NullHandlesAndMissingOutputsAreInvalidArguments()
    {
        IntPtr sampled = IntPtr.Zero;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxPlainClipSample(IntPtr.Zero, IntPtr.Zero, 0f, 0, &sampled));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxPlainClipSample(IntPtr.Zero, IntPtr.Zero, 0f, 0, null));

        float* values = null;
        nuint count = 0;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxPlainSkeletonRest(IntPtr.Zero, &values, &count));

        HkxPlainClipInfo info;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxPlainClipReadInfo(IntPtr.Zero, &info));
        int bone = 0;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxPlainClipTrackBone(IntPtr.Zero, 0, &bone));

        IntPtr roles = IntPtr.Zero;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxClipRolesRead(IntPtr.Zero, null, null, &roles));
        nuint roleCount = 0;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxClipRolesCount(IntPtr.Zero, &roleCount));
        HkxClipRoleInfo roleInfo;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxClipRoleReadInfo(IntPtr.Zero, 0, &roleInfo));
    }
}

public class HkxBehaviorGraphTests
{
    [DataFileFact(VanillaHkx.Animations)]
    public void ALocomotionGraphReadsStatesTransitionsBlendsAndClips()
    {
        var bytes = VanillaHkx.Actor("Character/Behaviors/Locomotion_8wayBlend.hkx");
        var file = HkxFile.FromBytes(bytes);
        Assert.Null(file.BehaviorError);
        var graph = file.Behavior!;
        Assert.Equal("Locomotion_8wayBlend.hkb", graph.Name);
        Assert.Equal(26, graph.Events.Length);
        Assert.Equal("walkStart", graph.EventName(5));
        Assert.Equal(9, graph.Variables.Length);
        Assert.Equal("Speed", graph.VariableName(1));
        Assert.Equal(HkbVariableType.Int32, graph.Variables[7].Kind);

        Assert.Equal(2, graph.StateMachines.Length);
        Assert.Equal(5, graph.States.Length);
        var root = graph.StateMachines[0];
        Assert.Equal("LocomotionRoot", graph.NodeAt(root.Node)!.Name);
        var wildcards = graph.WildcardsOf(root).ToArray();
        Assert.Equal(3, wildcards.Length);
        Assert.Equal("walkStart", graph.EventName(wildcards[0].EventId));
        Assert.Equal(0, wildcards[0].ToStateId);
        Assert.Equal(2560u, wildcards[0].Flags);
        Assert.Equal("blend_0.50s_Sync_0.5s", graph.NodeAt(wildcards[0].EffectNode)!.Name);
        Assert.Equal(2, graph.Effects.Length);
        var effect = graph.EffectOf(wildcards[0].EffectNode)!;
        Assert.Equal(0.5f, effect.Duration);
        Assert.Equal(0f, effect.StartFraction);
        Assert.Equal(0u, effect.Flags);
        Assert.Equal(0, effect.EndMode);
        Assert.Equal(0, effect.BlendCurve);
        Assert.Equal(8f / 30f, graph.Effects.Single(e => graph.NodeAt(e.Node)!.Name == "blend_0.50s_Sync_8f").Duration, 5);
        Assert.Null(graph.EffectOf(-1));

        Assert.Equal(12, graph.Blenders.Length);
        Assert.Equal(42, graph.BlendChildren.Length);
        var walkRun = graph.Blenders.Single(b => graph.NodeAt(b.Node)!.Name == "MeleeWalkRunBlend_Forward");
        Assert.True(walkRun.Parametric);
        Assert.Equal("Speed", graph.VariableName(walkRun.BlendParameterVariable));
        Assert.False(walkRun.Resolved);
        Assert.Equal(new[] { 80f, 370f }, graph.ChildrenOf(walkRun).Select(c => c.Weight).ToArray());

        Assert.Equal(34, graph.Clips.Length);
        Assert.Equal(@"Animations\1HM\WalkForward.hkt", graph.Clips[0].Animation);
        Assert.Equal(1, graph.Clips[0].Mode);
    }

    [DataFileFact(VanillaHkx.FarHarbor)]
    public void AGraphWhoseOnlyStateSwapsGraphsHasNoClips()
    {
        var bytes = VanillaHkx.Actor("DLC03/RadChicken/Behaviors/CritterRootBehavior.hkx", VanillaHkx.FarHarbor);
        var file = HkxFile.FromBytes(bytes);
        var graph = file.Behavior!;
        Assert.Equal("CritterRootBehavior.hkb", graph.Name);
        Assert.Equal(17, graph.Events.Length);
        Assert.Equal("RunSpeedMult", graph.Variables[4].Name);
        Assert.Equal(1f, graph.Variables[4].RealValue);
        Assert.Equal("DefaultState", Assert.Single(graph.States).Name);
        Assert.Empty(graph.Clips);
    }

    [DataFileFact(VanillaHkx.Animations)]
    public void LocomotionCyclicBlendWrappersExposeTheirBlenderEdges()
    {
        var bytes = VanillaHkx.Actor("Character/Behaviors/Locomotion_8wayBlend.hkx");
        var graph = HkxFile.FromBytes(bytes).Behavior!;
        Assert.Equal(4, graph.Edges.Length);
        Assert.All(graph.Edges, any =>
        {
            Assert.Equal(HkbEdgeRole.Wrapped, any.Role);
            Assert.Equal(HkbNodeKind.CyclicBlendTransition, graph.Nodes[any.Parent].Kind);
            Assert.Equal(HkbNodeKind.Blender, graph.Nodes[any.Child].Kind);
        });
        var walk = Array.FindIndex(graph.Nodes, node => node.Name == "MeleeWalkState_CBT");
        var edge = Assert.Single(graph.EdgesOf(walk));
        Assert.Equal("WalkForwardBlend", graph.Nodes[edge.Child].Name);
        Assert.Equal(0, edge.Slot);
        Assert.False(edge.HasBoneWeights);
    }

    [DataFileFact(VanillaHkx.Animations)]
    public void AScalarClipMemberIsListedWrittenAndReadBackByTheGraphReader()
    {
        var bytes = VanillaHkx.Actor("Character/Behaviors/Locomotion_8wayBlend.hkx");
        var graph = HkxFile.FromBytes(bytes).Behavior!;
        var clip = graph.Clips[0];
        var node = graph.NodeAt(clip.Node)!.Object;

        var members = HkxScalarEdit.List(bytes, node);
        var speed = members.Single(member => member.Name == "playbackSpeed");
        Assert.Equal(HkxScalarKind.Real, speed.Kind);
        Assert.Equal(clip.PlaybackSpeed, float.Parse(speed.Value, CultureInfo.InvariantCulture));
        var mode = members.Single(member => member.Name == "mode");
        Assert.True(mode.IsEnum);
        Assert.Equal("MODE_LOOPING", mode.EnumName);
        Assert.DoesNotContain(members, member => member.Name == "animationName");

        var written = HkxScalarEdit.Set(bytes, node, "playbackSpeed", "2.5");
        Assert.Equal(bytes.Length, written.Length);
        Assert.NotEqual(bytes, written);
        var after = HkxFile.FromBytes(written).Behavior!;
        Assert.Equal(2.5f, after.Clips[0].PlaybackSpeed);
        Assert.Equal(graph.Clips[1].PlaybackSpeed, after.Clips[1].PlaybackSpeed);
        Assert.Equal(clip.Animation, after.Clips[0].Animation);
        Assert.Equal(bytes, HkxScalarEdit.Set(bytes, node, "playbackSpeed", speed.Value));
    }

    [DataFileFact(VanillaHkx.Animations)]
    public void ARefusedScalarWriteThrowsWithTheStatusAndReason()
    {
        var bytes = VanillaHkx.Actor("Character/Behaviors/Locomotion_8wayBlend.hkx");
        var graph = HkxFile.FromBytes(bytes).Behavior!;
        var node = graph.NodeAt(graph.Clips[0].Node)!.Object;

        var missing = Assert.Throws<RadicleException>(() => HkxScalarEdit.Set(bytes, node, "noSuchMember", "1"));
        Assert.Equal(Status.NotFound, missing.Status);
        var text = Assert.Throws<RadicleException>(() => HkxScalarEdit.Set(bytes, node, "animationName", "x"));
        Assert.Equal(Status.InvalidArgument, text.Status);
        Assert.Contains("animationName", text.Message);
        var range = Assert.Throws<RadicleException>(() => HkxScalarEdit.Set(bytes, node, "mode", "128"));
        Assert.Equal(Status.InvalidArgument, range.Status);
        Assert.Throws<RadicleException>(() => HkxScalarEdit.List(bytes, graph.Nodes.Length + bytes.Length));
        Assert.Throws<ArgumentOutOfRangeException>(() => HkxScalarEdit.List(bytes, -1));
    }

    [DataFileFact(VanillaHkx.Animations)]
    public void CharacterPackfileExposesBehaviorRigAndAnimationsThroughHkxFile()
    {
        var bytes = VanillaHkx.Actor("RadRoach/Characters/RadRoachCharacter.hkx");
        var file = HkxFile.FromBytes(bytes);
        Assert.Null(file.Behavior);
        Assert.Null(file.Project);
        Assert.Null(file.CharacterError);
        var character = file.Character!;
        Assert.False(string.IsNullOrWhiteSpace(character.BehaviorFilename));
        Assert.False(string.IsNullOrWhiteSpace(character.RigName));
        Assert.NotEmpty(character.Animations);
    }

    [DataFileFact(VanillaHkx.Animations)]
    public void BehaviorGraphWithoutSequencesHasEmptySequencesTable()
    {
        var bytes = VanillaHkx.Actor("Character/Behaviors/Locomotion_8wayBlend.hkx");
        var graph = HkxFile.FromBytes(bytes).Behavior!;
        Assert.Empty(graph.Sequences);
        Assert.Null(graph.SequenceOf(-1));
    }

    [Fact]
    public void ProjectChainResolveReportsMissingFileInProblems()
    {
        var temp = Path.Combine(Path.GetTempPath(), "radicle-hkx-chain-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(temp);
        try
        {
            using var assets = AssetResolver.Open(temp, Array.Empty<string>());
            var chain = HkxProjectChain.Resolve(assets, "Meshes/AnimObjects/Baby/Baby.hkx");
            Assert.Empty(chain.Links);
            Assert.NotEmpty(chain.Problems);
            Assert.Null(chain.LinkOf("behaviour"));
        }
        finally
        {
            Directory.Delete(temp, recursive: true);
        }
    }

    [DataFileFact(VanillaHkx.Animations)]
    public void FileWrappersReadHashAndListBonesOfTheVanillaSkeleton()
    {
        using var temp = new TempDirectory();
        var skeletonPath = VanillaHkx.Extract(temp, VanillaHkx.Animations,
            "Meshes/Actors/Character/CharacterAssets/skeleton.hkx");
        var summary = HkxFileOps.ReadFile(skeletonPath);
        Assert.True(summary.SkeletonBoneCount > 0);

        var hash = HkxFileOps.FileSha256(skeletonPath);
        Assert.Equal(64, hash.Length);
        Assert.Equal(hash, HkxFileOps.FileSha256(skeletonPath));

        var boneNames = HkxFileOps.ReadSkeletonBoneNamesFile(skeletonPath);
        Assert.Equal(summary.SkeletonBoneCount, boneNames.Length);
        Assert.False(string.IsNullOrEmpty(boneNames[0]));
    }

    [Fact]
    public void FileWrappersReportStatusNamesAndFailures()
    {
        Assert.Equal("Ok", HkxFileOps.StatusName(0));
        Assert.Equal("BadMagic", HkxFileOps.StatusName(2));
        Assert.Equal("Unknown", HkxFileOps.StatusName(999));

        using var temp = new TempDirectory();
        var missing = Path.Combine(temp.Path, "missing.hkx");
        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => HkxFileOps.ReadFile(missing)).Status);
        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => HkxFileOps.FileSha256(missing)).Status);
        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => HkxFileOps.ReadSkeletonBoneNamesFile(missing)).Status);

        var invalid = temp.Write("invalid.hkx", new byte[64]);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => HkxFileOps.ReadFile(invalid)).Status);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => HkxFileOps.ReadSkeletonBoneNamesFile(invalid)).Status);

        Assert.Throws<ArgumentException>(() => HkxFileOps.ReadFile(string.Empty));
        Assert.Throws<ArgumentException>(() => HkxFileOps.FileSha256(string.Empty));
        Assert.Throws<ArgumentException>(() => HkxFileOps.ReadSkeletonBoneNamesFile(string.Empty));
    }
}

public class HkbIkModelTests
{
    private static void AssertSlicesAndBackReferencesAgree(HkbIkModel model)
    {
        for (var index = 0; index < model.FootIkDrivers.Length; ++index)
        {
            var driver = model.FootIkDrivers[index];
            Assert.InRange(driver.FirstLeg + driver.LegCount, 0, model.FootIkLegs.Length);
            Assert.Equal(driver.LegCount, model.LegsOf(driver).Count());
            Assert.All(model.LegsOf(driver), leg => Assert.Equal(index, leg.Driver));
        }

        for (var index = 0; index < model.FootIkControls.Length; ++index)
        {
            var controls = model.FootIkControls[index];
            Assert.InRange(controls.FirstLeg + controls.LegCount, 0, model.FootIkControlLegs.Length);
            Assert.Equal(controls.LegCount, model.LegsOf(controls).Count());
            Assert.All(model.LegsOf(controls), leg => Assert.Equal(index, leg.Controls));
        }

        for (var index = 0; index < model.BsLookAtModifiers.Length; ++index)
        {
            var modifier = model.BsLookAtModifiers[index];
            Assert.InRange(modifier.FirstBone + modifier.BoneCount, 0, model.BsLookAtBones.Length);
            Assert.Equal(modifier.BoneCount, model.BonesOf(modifier).Count());
            Assert.All(model.BonesOf(modifier), bone => Assert.Equal(index, bone.Modifier));
        }

        Assert.All(model.BsLookAtBones, bone => Assert.True(Enum.IsDefined(bone.Role)));

        for (var index = 0; index < model.HandIkDrivers.Length; ++index)
        {
            var driver = model.HandIkDrivers[index];
            Assert.InRange(driver.FirstHand + driver.HandCount, 0, model.HandIkHands.Length);
            Assert.Equal(driver.HandCount, model.HandsOf(driver).Count());
            Assert.All(model.HandsOf(driver), hand => Assert.Equal(index, hand.Driver));
        }

        for (var index = 0; index < model.HandIkControls.Length; ++index)
        {
            var controls = model.HandIkControls[index];
            Assert.InRange(controls.FirstHand + controls.HandCount, 0, model.HandIkControlHands.Length);
            Assert.Equal(controls.HandCount, model.HandsOf(controls).Count());
            Assert.All(model.HandsOf(controls), hand => Assert.Equal(index, hand.Controls));
        }

        Assert.All(model.FootIkDrivers, driver => Assert.True(Enum.IsDefined(driver.Kind)));
        Assert.All(model.HandIkDrivers, driver => Assert.True(Enum.IsDefined(driver.Kind)));
    }

    [Fact]
    public void EmptyBytesAreRefusedBeforeCallingNative()
    {
        Assert.Throws<ArgumentException>(() => HkbIkModel.FromBytes(ReadOnlySpan<byte>.Empty));
    }

    [Fact]
    public void BytesThatAreNotAPackfileSurfaceAsAParseError()
    {
        var error = Assert.Throws<RadicleException>(() => HkbIkModel.FromBytes(new byte[64]));
        Assert.Equal(Status.ParseError, error.Status);
    }

    [DataFileFact(VanillaHkx.Animations)]
    public void AGraphWithoutIkClassesHasNoIkModel()
    {
        Assert.Null(HkbIkModel.FromBytes(VanillaHkx.Actor("Character/Behaviors/Locomotion_8wayBlend.hkx")));
    }

    [DataFileFact(VanillaHkx.Animations)]
    public void ARootBehaviorExposesItsLookAtAndFootIkControlTables()
    {
        var model = HkbIkModel.FromBytes(VanillaHkx.Actor("Character/Behaviors/RaiderRootBehavior.hkx"))!;
        Assert.NotNull(model);
        Assert.NotEmpty(model.BsLookAtModifiers);
        Assert.NotEmpty(model.FootIkControls);
        AssertSlicesAndBackReferencesAgree(model);
    }

    [DataFileFact(VanillaHkx.Animations)]
    public void AWeaponBehaviorExposesItsHandIkControlTables()
    {
        var model = HkbIkModel.FromBytes(VanillaHkx.Actor("Character/Behaviors/WeaponBehavior.hkx"))!;
        Assert.NotNull(model);
        Assert.NotEmpty(model.HandIkControls);
        AssertSlicesAndBackReferencesAgree(model);
    }

    [Fact]
    public unsafe void EveryIkReaderRefusesANullHandle()
    {
        HkxIkSummary summary;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxIkReadSummary(IntPtr.Zero, &summary));
        HkxFootIkDriverInfo footDriver;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkDriverRead(IntPtr.Zero, 0, &footDriver));
        HkxFootIkLegInfo footLeg;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkLegRead(IntPtr.Zero, 0, &footLeg));
        HkxFootIkControlsInfo footControls;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkControlsRead(IntPtr.Zero, 0, &footControls));
        HkxFootIkControlLegInfo footControlLeg;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkControlLegRead(IntPtr.Zero, 0, &footControlLeg));
        HkxLookAtInfo lookAt;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxLookAtRead(IntPtr.Zero, 0, &lookAt));
        HkxBsLookAtInfo bsLookAt;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxBsLookAtRead(IntPtr.Zero, 0, &bsLookAt));
        HkxBsLookAtBoneInfo bsBone;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxBsLookAtBoneRead(IntPtr.Zero, 0, &bsBone));
        HkxHandIkDriverInfo handDriver;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkDriverRead(IntPtr.Zero, 0, &handDriver));
        HkxHandIkHandInfo hand;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkHandRead(IntPtr.Zero, 0, &hand));
        HkxHandIkControlsInfo handControls;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkControlsRead(IntPtr.Zero, 0, &handControls));
        HkxHandIkControlHandInfo controlHand;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkControlHandRead(IntPtr.Zero, 0, &controlHand));

        byte* bytes = null;
        nuint size = 0;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkDriverName(IntPtr.Zero, 0, &bytes, &size));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkControlsName(IntPtr.Zero, 0, &bytes, &size));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxLookAtName(IntPtr.Zero, 0, &bytes, &size));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxBsLookAtName(IntPtr.Zero, 0, &bytes, &size));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkDriverName(IntPtr.Zero, 0, &bytes, &size));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkHandLocalFrameName(IntPtr.Zero, 0, &bytes, &size));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkControlsName(IntPtr.Zero, 0, &bytes, &size));
        Assert.True(bytes == null);
    }

    [DataFileFact(VanillaHkx.Animations)]
    public unsafe void AnIndexPastTheEndOfATableIsAnInvalidArgumentNotACrash()
    {
        var packfile = VanillaHkx.Actor("Character/Behaviors/RaiderRootBehavior.hkx");
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = packfile)
        {
            Assert.Equal(Status.Ok, RadicleNative.HkxRead(pointer, (nuint)packfile.Length, &handle));
        }

        try
        {
            HkxIkSummary summary;
            Assert.Equal(Status.Ok, RadicleNative.HkxIkReadSummary(handle, &summary));
            HkxFootIkLegInfo leg;
            Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkLegRead(handle, summary.FootIkLegCount, &leg));
            HkxBsLookAtBoneInfo bone;
            Assert.Equal(Status.InvalidArgument, RadicleNative.HkxBsLookAtBoneRead(handle, summary.BsLookAtBoneCount, &bone));
            byte* bytes = null;
            nuint size = 0;
            Assert.Equal(Status.InvalidArgument, RadicleNative.HkxLookAtName(handle, summary.LookAtCount, &bytes, &size));
            Assert.True(bytes == null);
        }
        finally
        {
            RadicleNative.HkxDestroy(handle);
        }
    }
}

public class PlainCollisionTests
{
    private const uint WoodCrateCrc = 341181474U;
    private const uint MetalCrc = 0x064003D4U;

    private static string NamesPlugin(TempDirectory directory) =>
        directory.Write("Names.esm", Build(0x1, Array.Empty<string>(),
            Top("COLL",
                new Rec("COLL", 0x800, new[] { ("BNAM", U32(0)), ("MNAM", Z("L_UNIDENTIFIED")) }),
                new Rec("COLL", 0x801, new[] { ("BNAM", U32(1)), ("MNAM", Z("L_STATIC")) }),
                new Rec("COLL", 0x802, new[] { ("BNAM", U32(3)), ("MNAM", Z("L_CLUTTER")) })),
            Top("MATT",
                new Rec("MATT", 0x803, new[] { ("EDID", Z("MaterialWoodCrate")), ("BNAM", BitConverter.GetBytes(0.75f)) }),
                new Rec("MATT", 0x804, new[] { ("EDID", Z("Metal")) }))));

    [Fact]
    public void MaterialBuoyancyReturnsBnamOrNullWhenUnknown()
    {
        using var directory = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { NamesPlugin(directory) });
        using var names = PlainCollisionNames.Build(env);
        uint woodId = 0;
        uint metalId = 0;
        for (int i = 0; i < names.MaterialCount; ++i)
        {
            var entry = names.MaterialAt(i);
            if (entry?.Name == "MaterialWoodCrate") woodId = entry.Value.Id;
            if (entry?.Name == "Metal") metalId = entry.Value.Id;
        }
        Assert.NotEqual(0u, woodId);
        Assert.NotEqual(0u, metalId);
        Assert.Equal(0.75f, names.MaterialBuoyancy(woodId));
        Assert.Equal(0.0f, names.MaterialBuoyancy(metalId));
        Assert.Null(names.MaterialBuoyancy(0xdeadbeefu));
        names.Dispose();
        Assert.Throws<ObjectDisposedException>(() => names.MaterialBuoyancy(woodId));
    }

    private static string ListsPlugin(TempDirectory directory) =>
        directory.Write("Lists.esm", Build(0x1, Array.Empty<string>(),
            Top("COLL",
                new Rec("COLL", 0x800, new[] { ("BNAM", U32(0)), ("MNAM", Z("L_UNIDENTIFIED")), ("CNAM", U32(0x801)) }),
                new Rec("COLL", 0x801, new[] { ("BNAM", U32(1)), ("MNAM", Z("L_STATIC")), ("CNAM", U32(0x800, 0x802)) }),
                new Rec("COLL", 0x802, new[] { ("BNAM", U32(3)), ("MNAM", Z("L_CLUTTER")) }),
                new Rec("COLL", 0x805, new[] { ("BNAM", U32(5)), ("MNAM", Z("L_NAVCUT")) }))));

    // Detects (invariant): the managed flag reading the wrong layer or the wrong sense: only an empty list that no other layer lists is true; a listed empty layer, a gap and an index past the table are false.
    [Fact]
    public void FlagsOnlyAnEmptyListNoOtherLayerListsAsCollidingWithNothing()
    {
        using var directory = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { ListsPlugin(directory) });
        using var names = PlainCollisionNames.Build(env);
        Assert.False(names.CollidesWithNothing(0));
        Assert.False(names.CollidesWithNothing(1));
        Assert.False(names.CollidesWithNothing(2));
        Assert.False(names.CollidesWithNothing(3));
        Assert.True(names.CollidesWithNothing(5));
        Assert.False(names.CollidesWithNothing(4000));
        names.Dispose();
        Assert.Throws<ObjectDisposedException>(() => names.CollidesWithNothing(5));
    }

    // Detects (invariant): the managed list read returning FormIDs instead of layer indexes, freeing the table's array, or a gap, an unlisted layer and an index past the table not coming back empty.
    [Fact]
    public void ReturnsTheCollidesWithListAsLayerIndexes()
    {
        using var directory = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { ListsPlugin(directory) });
        using var names = PlainCollisionNames.Build(env);
        Assert.Equal(new uint[] { 1 }, names.CollidesWith(0));
        Assert.Equal(new uint[] { 0, 3 }, names.CollidesWith(1));
        Assert.Equal(new uint[] { 0, 3 }, names.CollidesWith(1));
        Assert.Empty(names.CollidesWith(2));
        Assert.Empty(names.CollidesWith(3));
        Assert.Empty(names.CollidesWith(5));
        Assert.Empty(names.CollidesWith(4000));
        names.Dispose();
        Assert.Throws<ObjectDisposedException>(() => names.CollidesWith(1));
    }

    [Fact]
    public void ANifWithoutCollisionHasNoBodiesOrShapes()
    {
        var model = PlainCollision.FromBytes(NifFixtures.FullNif());
        Assert.Empty(model.Bodies);
        Assert.Empty(model.Shapes);
        Assert.Empty(model.Constraints);
        Assert.Empty(model.Bones);
        Assert.Empty(model.BoneToBodyBySystem);
        Assert.Equal(0u, model.SkippedShapes);
    }

    [Fact]
    public void AnUndecodableCollisionPayloadYieldsNoBodies()
    {
        var model = PlainCollision.FromBytes(NifFixtures.CollisionNif());
        Assert.Empty(model.Bodies);
        Assert.Empty(model.Shapes);
    }

    [Fact]
    public void RefusesEmptyAndMalformedBytes()
    {
        Assert.Throws<ArgumentException>(() => PlainCollision.FromBytes(ReadOnlySpan<byte>.Empty));
        Assert.Throws<RadicleException>(() => PlainCollision.FromBytes(new byte[] { 1, 2, 3, 4 }));
    }

    [Fact]
    public void NamesLayersAndMaterialsFromTheEnvironmentRecords()
    {
        using var directory = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { NamesPlugin(directory) });
        using var names = PlainCollisionNames.Build(env);
        Assert.Equal("L_UNIDENTIFIED", names.Layer(0));
        Assert.Equal("L_STATIC", names.Layer(1));
        Assert.Null(names.Layer(2));
        Assert.Equal("L_CLUTTER", names.Layer(3));
        Assert.Null(names.Layer(4000));
        Assert.Equal(4, names.LayerCount);
        Assert.Equal("MaterialWoodCrate", names.Material(WoodCrateCrc));
        Assert.Equal("Metal", names.Material(MetalCrc));
        Assert.Null(names.Material(1));
        Assert.Equal(2, names.MaterialCount);
        var listed = new[] { names.MaterialAt(0)!.Value, names.MaterialAt(1)!.Value };
        Assert.True(listed[0].Id < listed[1].Id);
        Assert.All(listed, material => Assert.Equal(material.Name, names.Material(material.Id)));
        Assert.Null(names.MaterialAt(2));
        Assert.Throws<ArgumentOutOfRangeException>(() => names.MaterialAt(-1));
    }

    [Fact]
    public void NamesOutliveTheEnvironmentTheyWereBuiltFrom()
    {
        using var directory = new TempDirectory();
        PlainCollisionNames names;
        using (var env = RadicleEnvironment.Load(new[] { NamesPlugin(directory) }))
        {
            names = PlainCollisionNames.Build(env);
        }
        using (names)
        {
            Assert.Equal("L_STATIC", names.Layer(1));
            Assert.Equal("Metal", names.Material(MetalCrc));
        }
    }

    [Fact]
    public void AnEnvironmentWithoutCollOrMattHasEmptyTables()
    {
        using var directory = new TempDirectory();
        var path = directory.Write("Empty.esm", Build(0x1, Array.Empty<string>()));
        using var env = RadicleEnvironment.Load(new[] { path });
        using var names = PlainCollisionNames.Build(env);
        Assert.Null(names.Layer(0));
        Assert.Null(names.Material(MetalCrc));
        Assert.Equal(0, names.LayerCount);
        Assert.Equal(0, names.MaterialCount);
    }

    [Fact]
    public void ADisposedNamesTableRefusesLookups()
    {
        using var directory = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { NamesPlugin(directory) });
        var names = PlainCollisionNames.Build(env);
        names.Dispose();
        names.Dispose();
        Assert.Throws<ObjectDisposedException>(() => names.Layer(0));
        Assert.Throws<ObjectDisposedException>(() => names.Material(MetalCrc));
        Assert.Throws<ObjectDisposedException>(() => names.LayerCount);
    }

    [Fact]
    public void BuildingNamesFromADisposedEnvironmentThrows()
    {
        using var directory = new TempDirectory();
        var env = RadicleEnvironment.Load(new[] { NamesPlugin(directory) });
        env.Dispose();
        Assert.Throws<ObjectDisposedException>(() => PlainCollisionNames.Build(env));
        Assert.Throws<ArgumentNullException>(() => PlainCollisionNames.Build(null!));
    }
}

public class HkxQueryTests
{
    [DataFileFact(VanillaHkx.Animations)]
    public void PosesAClipAgainstTheSkeletonAndReadsBoneMotion()
    {
        var skeleton = VanillaHkx.Actor("Turret/CharacterAssets/TurretMountedSkeleton.hkx");
        var clip = VanillaHkx.Actor("Turret/Animations/Mounted/Idle_WeapReady.hkx");
        var rest = HkxPlain.SkeletonRest(skeleton);

        var pose = HkxPlain.PoseAt(skeleton, clip, 0);
        Assert.Equal(rest.Length, pose.Bones.Length);
        Assert.True(pose.Duration > 0);
        Assert.True(pose.FrameCount > 0);
        Assert.True(Enum.IsDefined(HkxPlain.SkeletonMatch(skeleton, clip)));

        var read = 0;
        for (var bone = 0; bone < rest.Length; ++bone)
        {
            var motion = HkxPlain.BoneMotion(skeleton, clip, bone, 2);
            if (motion is null) continue;
            Assert.Equal(bone, motion.Bone);
            Assert.Equal(Math.Min(2, motion.FrameCount), motion.Samples.Length);
            ++read;
        }
        Assert.True(read > 0);
    }

    [DataFileFact(VanillaHkx.Animations)]
    public void ReadsTheExtractedMotionSummaryPathAndMarks()
    {
        var clip = VanillaHkx.Actor("Turret/Animations/Mounted/Idle_WeapReady.hkx");
        var motion = HkxPlain.MotionAt(clip, 0);
        var path = HkxPlain.MotionPath(clip, 4);
        var marks = HkxPlain.MotionSecondMarks(clip);
        if (motion.Previewable)
        {
            Assert.InRange(path.Length, 1, 4);
            Assert.NotEmpty(marks);
        }
        else
        {
            Assert.Empty(path);
            Assert.Empty(marks);
        }

        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => HkxPlain.MotionAt(clip, -1)).Status);
    }
}
