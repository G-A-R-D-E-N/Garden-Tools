using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using Radicle.Interop.Native;
using Xunit;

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
    private static byte[] Fixture(string underActors)
    {
        for (var dir = new DirectoryInfo(AppContext.BaseDirectory); dir != null; dir = dir.Parent)
        {
            var file = Path.Combine(dir.FullName, "Radicle", "tests", "fixtures", "hkx", "Meshes", "Actors", underActors);
            if (File.Exists(file)) return File.ReadAllBytes(file);
        }

        throw new FileNotFoundException("Missing committed HKX fixture " + underActors);
    }

    [Fact]
    public void ALocomotionGraphReadsStatesTransitionsBlendsAndClips()
    {
        var bytes = Fixture("Character/Behaviors/Locomotion_8wayBlend.hkx");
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

    [Fact]
    public void AGraphWhoseOnlyStateSwapsGraphsHasNoClips()
    {
        var bytes = Fixture("DLC03/RadChicken/Behaviors/CritterRootBehavior.hkx");
        var file = HkxFile.FromBytes(bytes);
        var graph = file.Behavior!;
        Assert.Equal("CritterRootBehavior.hkb", graph.Name);
        Assert.Equal(17, graph.Events.Length);
        Assert.Equal("RunSpeedMult", graph.Variables[4].Name);
        Assert.Equal(1f, graph.Variables[4].RealValue);
        Assert.Equal("DefaultState", Assert.Single(graph.States).Name);
        Assert.Empty(graph.Clips);
    }

    [Fact]
    public void LocomotionCyclicBlendWrappersExposeTheirBlenderEdges()
    {
        var bytes = Fixture("Character/Behaviors/Locomotion_8wayBlend.hkx");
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

    [Fact]
    public void AScalarClipMemberIsListedWrittenAndReadBackByTheGraphReader()
    {
        var bytes = Fixture("Character/Behaviors/Locomotion_8wayBlend.hkx");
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

    [Fact]
    public void ARefusedScalarWriteThrowsWithTheStatusAndReason()
    {
        var bytes = Fixture("Character/Behaviors/Locomotion_8wayBlend.hkx");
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

    [Fact]
    public void CharacterPackfileExposesBehaviorRigAndAnimationsThroughHkxFile()
    {
        var bytes = Fixture("RadRoach/Characters/RadRoachCharacter.hkx");
        var file = HkxFile.FromBytes(bytes);
        Assert.Null(file.Behavior);
        Assert.Null(file.Project);
        Assert.Null(file.CharacterError);
        var character = file.Character!;
        Assert.False(string.IsNullOrWhiteSpace(character.BehaviorFilename));
        Assert.False(string.IsNullOrWhiteSpace(character.RigName));
        Assert.NotEmpty(character.Animations);
    }

    [Fact]
    public void BehaviorGraphWithoutSequencesHasEmptySequencesTable()
    {
        var bytes = Fixture("Character/Behaviors/Locomotion_8wayBlend.hkx");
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
}
