using System;
using System.Linq;
using System.Numerics;
using Radicle.Interop.Native;
using Xunit;

namespace Radicle.Interop.Tests;

public sealed class ClothDataTests
{
    [Fact]
    public void ReadsEveryRowOfAClothPackfile()
    {
        var cloth = ClothData.FromPackfile(PhysicsModelFixtures.ClothPackfile());

        var collidable = Assert.Single(cloth.Collidables);
        Assert.Equal("Coat_Skirt", collidable.Name);
        Assert.Equal((long?)1, collidable.ShapeObject);
        Assert.Equal(16, collidable.Transform.Length);
        Assert.Equal(2.5f, collidable.Transform[12]);
        Assert.Equal(0.2f, collidable.PinchDetectionRadius);

        var capsule = Assert.Single(cloth.Capsules);
        Assert.Equal(0.35f, capsule.Radius);
        Assert.Equal(1.5f, capsule.End.X);

        var tapered = Assert.Single(cloth.TaperedCapsules);
        Assert.Equal(0.1f, tapered.SmallRadius);
        Assert.Equal(0.3f, tapered.BigRadius);

        Assert.Equal(2, cloth.BoneNames.Count);
        Assert.Equal("Spine1", cloth.BoneNames[1]);

        var sim = Assert.Single(cloth.SimMeshes);
        Assert.Equal("SimCoat", sim.Name);
        Assert.Equal(-9.81f, sim.Gravity.Z);
        Assert.Equal(4u, sim.SubSteps);
        Assert.Equal(12u, sim.ParticleCount);
        Assert.Equal(new ushort[] { 0, 3 }, sim.FixedParticles);
        Assert.Equal(3, sim.TriangleIndices.Length);
        Assert.Equal((ushort)2, sim.TriangleIndices[2]);
        Assert.True(sim.DoNormals);

        var buffer = Assert.Single(cloth.Buffers);
        Assert.Equal("CoatSimBuffer", buffer.Name);
        Assert.Equal(12u, buffer.NumVertices);
        Assert.Equal(1u, buffer.NumTriangles);
    }

    [Fact]
    public void ReadsTheClothBlockOfANif()
    {
        var blocks = ClothData.FromNif(PhysicsModelFixtures.ClothNif(PhysicsModelFixtures.ClothPackfile()));

        var block = Assert.Single(blocks);
        Assert.Equal(0, block.Block);
        Assert.Single(block.Cloth.SimMeshes);
        Assert.Equal(2, block.Cloth.BoneNames.Count);
    }

    [Fact]
    public void ANifWithoutClothBlocksListsNone()
    {
        Assert.Empty(ClothData.FromNif(NifFixtures.FullNif()));
    }

    [Fact]
    public void RefusesEmptyAndMalformedBytes()
    {
        Assert.Throws<ArgumentException>(() => ClothData.FromPackfile(ReadOnlySpan<byte>.Empty));
        Assert.Throws<ArgumentException>(() => ClothData.FromNif(ReadOnlySpan<byte>.Empty));
        var packfile = Assert.Throws<RadicleException>(() => ClothData.FromPackfile(new byte[] { 1, 2, 3, 4 }));
        Assert.Equal(Status.ParseError, packfile.Status);
        Assert.Throws<RadicleException>(() => ClothData.FromNif(new byte[] { 1, 2, 3, 4 }));
    }
}

public sealed class NifParticleEmitterTests
{
    private static void Prefix(NifFixtures.Writer w, int name, uint order, int target, bool active)
    {
        w.I32(name);
        w.U32(order);
        w.I32(target);
        w.U8((byte)(active ? 1 : 0));
        foreach (var value in new[] { 2.0f, 0.5f, 0.25f, 0.1f, 3.0f, 0.2f, 1.0f, 0.5f, 0.25f, 0.9f, 4.0f, 0.4f, 1.5f, 0.3f }) w.F32(value);
    }

    private static byte[] EmitterNif()
    {
        var box = new NifFixtures.Writer();
        Prefix(box, 0, 1000, 4, true);
        box.I32(4);
        foreach (var value in new[] { 10.0f, 20.0f, 30.0f }) box.F32(value);

        var cylinder = new NifFixtures.Writer();
        Prefix(cylinder, 1, 1001, 4, false);
        cylinder.I32(4);
        foreach (var value in new[] { 5.0f, 12.0f }) cylinder.F32(value);

        var sphere = new NifFixtures.Writer();
        Prefix(sphere, 2, 1002, 4, true);
        sphere.I32(-1);
        sphere.F32(7.5f);

        var mesh = new NifFixtures.Writer();
        Prefix(mesh, 3, 1003, 4, true);
        mesh.U32(2);
        mesh.I32(4);
        mesh.I32(5);
        mesh.U32(1);
        mesh.U32(2);
        foreach (var value in new[] { 0.0f, 1.0f, 0.0f }) mesh.F32(value);

        var position = new NifFixtures.Writer();
        position.I32(0);
        position.U32(6000);
        position.I32(-1);
        position.U8(1);

        return PhysicsModelFixtures.Nif(
            new[] { "BoxEmit", "CylEmit", "SphEmit", "MeshEmit" },
            new[]
            {
                ("NiPSysBoxEmitter", box.Bytes()),
                ("NiPSysCylinderEmitter", cylinder.Bytes()),
                ("NiPSysSphereEmitter", sphere.Bytes()),
                ("NiPSysMeshEmitter", mesh.Bytes()),
                ("NiPSysPositionModifier", position.Bytes()),
                ("NiPSysPositionModifier", position.Bytes()),
            },
            new[] { 0 });
    }

    [Fact]
    public void ReadsTheTypedParametersOfEveryEmitterKind()
    {
        var emitters = NifParticleEmitters.Read(EmitterNif());

        Assert.Equal(4, emitters.Count);

        var box = emitters[0];
        Assert.Equal(NifEmitterKind.Box, box.Kind);
        Assert.Equal(0, box.Block);
        Assert.Equal("BoxEmit", box.Name);
        Assert.Equal(1000u, box.Order);
        Assert.Equal(4, box.Target);
        Assert.True(box.Active);
        Assert.Equal(2.0f, box.Speed);
        Assert.Equal(0.9f, box.InitialColor.W);
        Assert.Equal(1.5f, box.LifeSpan);
        Assert.Equal(4, box.EmitterObject);
        Assert.Equal(10.0f, box.Width);
        Assert.Equal(20.0f, box.Height);
        Assert.Equal(30.0f, box.Depth);
        Assert.Empty(box.MeshBlocks);

        var cylinder = emitters[1];
        Assert.Equal(NifEmitterKind.Cylinder, cylinder.Kind);
        Assert.Equal("CylEmit", cylinder.Name);
        Assert.False(cylinder.Active);
        Assert.Equal(5.0f, cylinder.Radius);
        Assert.Equal(12.0f, cylinder.Height);

        var sphere = emitters[2];
        Assert.Equal(NifEmitterKind.Sphere, sphere.Kind);
        Assert.Equal("SphEmit", sphere.Name);
        Assert.Equal(-1, sphere.EmitterObject);
        Assert.Equal(7.5f, sphere.Radius);

        var mesh = emitters[3];
        Assert.Equal(NifEmitterKind.Mesh, mesh.Kind);
        Assert.Equal("MeshEmit", mesh.Name);
        Assert.Equal(1u, mesh.InitialVelocityType);
        Assert.Equal(2u, mesh.EmissionType);
        Assert.Equal(1.0f, mesh.EmissionAxis.Y);
        Assert.Equal(new[] { 4, 5 }, mesh.MeshBlocks.ToArray());
    }

    [Fact]
    public void ANifWithoutEmittersListsNone()
    {
        Assert.Empty(NifParticleEmitters.Read(NifFixtures.ParticleNif(2)));
    }

    [Fact]
    public void RefusesEmptyAndMalformedBytes()
    {
        Assert.Throws<ArgumentException>(() => NifParticleEmitters.Read(ReadOnlySpan<byte>.Empty));
        Assert.Throws<RadicleException>(() => NifParticleEmitters.Read(Enumerable.Repeat((byte)7, 16).ToArray()));
    }
}

public sealed class NifConnectPointTests
{
    private sealed record Point(string Parent, string Name, float[] Rotation, float[] Translation, float Scale);

    private static readonly Point Muzzle = new("Chest", "P-Muzzle", new[] { 1f, 0f, 0f, 0f }, new[] { 1f, 2f, 3f }, 1f);

    private static readonly Point Grip = new("", "P-Grip", new[] { 0.5f, 0.5f, 0.5f, 0.5f }, new[] { -4f, 0.25f, 8f }, 2f);

    private static (string, byte[]) Node(int name, float[] translation, params int[] children)
    {
        var w = new NifFixtures.Writer();
        w.I32(name);
        w.U32(0);
        w.I32(-1);
        w.U32(0);
        w.Transform(translation, 1f);
        w.I32(-1);
        w.U32((uint)children.Length);
        foreach (var child in children) w.I32(child);
        return ("NiNode", w.Bytes());
    }

    private static (string, byte[]) Parents(int name, params Point[] points)
    {
        var w = new NifFixtures.Writer();
        w.I32(name);
        w.U32((uint)points.Length);
        foreach (var point in points)
        {
            w.Sized(point.Parent);
            w.Sized(point.Name);
            foreach (var value in point.Rotation) w.F32(value);
            foreach (var value in point.Translation) w.F32(value);
            w.F32(point.Scale);
        }
        return ("BSConnectPoint::Parents", w.Bytes());
    }

    private static (string, byte[]) Children(int name, bool skinned, params string[] names)
    {
        var w = new NifFixtures.Writer();
        w.I32(name);
        w.U8((byte)(skinned ? 1 : 0));
        w.U32((uint)names.Length);
        foreach (var value in names) w.Sized(value);
        return ("BSConnectPoint::Children", w.Bytes());
    }

    private static readonly float[] Origin = { 0f, 0f, 0f };

    [Fact]
    public void ReadsParentsAndChildrenBlocksInFileOrder()
    {
        var nif = PhysicsModelFixtures.Nif(
            new[] { "Root", "Chest", "CPA", "CPT" },
            new[] { Node(0, Origin, 1), Node(1, Origin), Parents(2, Muzzle, Grip), Children(3, true, "C-Barrel", "C-Grip") },
            new[] { 0 });

        var set = NifConnectPoints.Read(nif);

        Assert.Equal(2, set.Points.Count);
        var muzzle = set.Points[0];
        Assert.Equal(2, muzzle.Block);
        Assert.Equal("CPA", muzzle.BlockName);
        Assert.Equal("Chest", muzzle.Parent);
        Assert.Equal("P-Muzzle", muzzle.Name);
        Assert.Equal(new[] { 1f, 0f, 0f, 0f }, muzzle.Rotation);
        Assert.Equal(new Vector3(1f, 2f, 3f), muzzle.Translation);
        Assert.Equal(1f, muzzle.Scale);
        Assert.Equal(NifConnectPointResolution.Resolved, muzzle.Resolution);
        Assert.Equal(new Vector3(1f, 2f, 3f), muzzle.WorldPosition);
        Assert.True(muzzle.IsCpa);

        var grip = set.Points[1];
        Assert.Equal("P-Grip", grip.Name);
        Assert.Equal(new[] { 0.5f, 0.5f, 0.5f, 0.5f }, grip.Rotation);
        Assert.Equal(2f, grip.Scale);
        Assert.Equal(NifConnectPointResolution.Local, grip.Resolution);
        Assert.Equal(new Vector3(-4f, 0.25f, 8f), grip.WorldPosition);

        Assert.Equal(new[] { "C-Barrel", "C-Grip" }, set.ChildTargets.ToArray());
        Assert.True(set.HasSkinnedChildren);
    }

    [Fact]
    public void WorldPositionAddsTheNamedParentTranslation()
    {
        var nif = PhysicsModelFixtures.Nif(
            new[] { "Root", "Chest", "CPA" },
            new[] { Node(0, Origin, 1), Node(1, new[] { 10f, 0f, 0f }), Parents(2, Muzzle, Grip) },
            new[] { 0 });

        var set = NifConnectPoints.Read(nif);

        Assert.Equal(new Vector3(11f, 2f, 3f), set.Points[0].WorldPosition);
        Assert.Equal(new Vector3(-4f, 0.25f, 8f), set.Points[1].WorldPosition);
        Assert.Empty(set.ChildTargets);
        Assert.False(set.HasSkinnedChildren);
    }

    [Fact]
    public void AParentNoNodeNamesIsUnresolvedAndKeepsItsTranslation()
    {
        var ghost = Muzzle with { Parent = "Ghost" };
        var nif = PhysicsModelFixtures.Nif(
            new[] { "Root", "Other" },
            new[] { Node(0, Origin), Parents(1, ghost) },
            new[] { 0 });

        var point = Assert.Single(NifConnectPoints.Read(nif).Points);

        Assert.Equal(NifConnectPointResolution.Unresolved, point.Resolution);
        Assert.Equal(point.Translation, point.WorldPosition);
        Assert.False(point.IsCpa);
    }

    [Fact]
    public void ANifWithoutConnectPointBlocksListsNone()
    {
        var set = NifConnectPoints.Read(NifFixtures.FullNif());

        Assert.Empty(set.Points);
        Assert.Empty(set.ChildTargets);
        Assert.False(set.HasSkinnedChildren);
    }

    [Fact]
    public void RefusesEmptyAndMalformedBytes()
    {
        Assert.Throws<ArgumentException>(() => NifConnectPoints.Read(ReadOnlySpan<byte>.Empty));
        Assert.Throws<RadicleException>(() => NifConnectPoints.Read(new byte[] { 1, 2, 3, 4 }));
    }
}
