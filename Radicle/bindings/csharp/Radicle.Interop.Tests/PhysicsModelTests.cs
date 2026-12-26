using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Numerics;
using System.Runtime.InteropServices;
using System.Text;
using System;
using Radicle.Interop.Native;
using Radicle.Interop;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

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

internal sealed class PackObject
{
    private readonly List<(int Source, int Target)> _local = new();
    private readonly List<(int Source, int Object)> _global = new();

    public PackObject(string className, int size)
    {
        ClassName = className;
        Bytes = new byte[size];
    }

    public string ClassName { get; }

    public byte[] Bytes { get; }

    public IReadOnlyList<(int Source, int Target)> Local => _local;

    public IReadOnlyList<(int Source, int Object)> Global => _global;

    public void U16(int at, ushort value) => BinaryPrimitives.WriteUInt16LittleEndian(Bytes.AsSpan(at), value);

    public void U32(int at, uint value) => BinaryPrimitives.WriteUInt32LittleEndian(Bytes.AsSpan(at), value);

    public void F32(int at, float value) => BinaryPrimitives.WriteSingleLittleEndian(Bytes.AsSpan(at), value);

    public void Text(int at, string value) => Encoding.ASCII.GetBytes(value).CopyTo(Bytes, at);

    public void LinkLocal(int source, int target) => _local.Add((source, target));

    public void LinkGlobal(int source, int target) => _global.Add((source, target));
}

internal static class PhysicsModelFixtures
{
    private const uint Magic0 = 0x57E0E057u;
    private const uint Magic1 = 0x10C0C010u;
    private const int FileHeader = 0x40;
    private const int SectionHeader = 0x40;
    private const byte Pad = 0xFF;

    internal static byte[] ClothPackfile()
    {
        var collidable = new PackObject("hclCollidable", 176);
        collidable.LinkLocal(16, 0x90);
        collidable.Text(0x90, "Coat_Skirt");
        collidable.F32(32, 1.0f);
        collidable.F32(80, 2.5f);
        collidable.F32(132, 0.2f);
        collidable.LinkGlobal(136, 1);

        var capsule = new PackObject("hclCapsuleShape", 96);
        capsule.F32(32, 0.5f);
        capsule.F32(48, 1.5f);
        capsule.F32(64 + 8, 1.0f);
        capsule.F32(80, 0.35f);
        capsule.F32(84, 0.8f);

        var tapered = new PackObject("hclTaperedCapsuleShape", 176);
        tapered.F32(144, 0.1f);
        tapered.F32(148, 0.3f);
        tapered.F32(152, 1.2f);
        tapered.F32(156, 0.9f);

        var skeleton = new PackObject("hkaSkeleton", 0x100);
        skeleton.LinkLocal(0x28, 0x80);
        skeleton.U32(0x30, 2);
        skeleton.LinkLocal(0x80, 0xC0);
        skeleton.LinkLocal(0x90, 0xD0);
        skeleton.Text(0xC0, "Pelvis");
        skeleton.Text(0xD0, "Spine1");

        var sim = new PackObject("hclSimClothData", 0x200);
        sim.F32(16 + 8, -9.81f);
        sim.F32(32, 0.05f);
        sim.F32(36, 0.01f);
        sim.U32(40, 4u);
        sim.Bytes[44] = 1;
        sim.Bytes[45] = 1;
        sim.Bytes[46] = 0;
        sim.LinkLocal(48, 0x190);
        sim.Text(0x190, "SimCoat");
        sim.U32(64, 12u);
        sim.LinkLocal(72, 0x1B0);
        sim.U32(80, 2u);
        sim.U16(0x1B0, 0);
        sim.U16(0x1B2, 3);
        sim.LinkLocal(88, 0x1C0);
        sim.U32(96, 3u);
        sim.U16(0x1C0, 0);
        sim.U16(0x1C2, 1);
        sim.U16(0x1C4, 2);
        sim.F32(120, 1.5f);
        sim.U32(300, 64u);
        sim.F32(304, 0.04f);
        sim.Bytes[332] = 1;

        var buffer = new PackObject("hclBufferDefinition", 96);
        buffer.LinkLocal(16, 0x48);
        buffer.Text(0x48, "CoatSimBuffer");
        buffer.U32(24, 1u);
        buffer.U32(28, 2u);
        buffer.U32(32, 12u);
        buffer.U32(36, 1u);

        var classes = new[]
        {
            (1u, "hclCollidable"), (2u, "hclCapsuleShape"), (3u, "hclTaperedCapsuleShape"),
            (4u, "hkaSkeleton"), (5u, "hclSimClothData"), (6u, "hclBufferDefinition"),
        };
        return Packfile(classes, new[] { collidable, capsule, tapered, skeleton, sim, buffer }, 16);
    }

    internal static byte[] ClothNif(byte[] packfile)
    {
        var block = new NifFixtures.Writer();
        block.I32(-1);
        block.U32((uint)packfile.Length);
        block.Append(packfile);
        return Nif(Array.Empty<string>(), new[] { ("BSClothExtraData", block.Bytes()) }, Array.Empty<int>());
    }

    internal static byte[] Nif(IReadOnlyList<string> strings, IReadOnlyList<(string Type, byte[] Data)> blocks, IReadOnlyList<int> roots)
    {
        var types = new List<string>();
        var indices = new List<ushort>();
        foreach (var block in blocks)
        {
            var found = types.IndexOf(block.Type);
            if (found < 0)
            {
                types.Add(block.Type);
                found = types.Count - 1;
            }
            indices.Add((ushort)found);
        }

        var w = new NifFixtures.Writer();
        w.Text("Gamebryo File Format, Version 20.2.0.7\n");
        w.U32(0x14020007U);
        w.U8(1);
        w.U32(12);
        w.U32((uint)blocks.Count);
        w.U32(130);
        for (var i = 0; i < 4; ++i) w.ShortString("");
        w.U16((ushort)types.Count);
        foreach (var type in types) w.Sized(type);
        foreach (var index in indices) w.U16(index);
        foreach (var block in blocks) w.U32((uint)block.Data.Length);
        w.U32((uint)strings.Count);
        w.U32(0);
        foreach (var value in strings) w.Sized(value);
        w.U32(0);
        foreach (var block in blocks) w.Append(block.Data);
        w.U32((uint)roots.Count);
        foreach (var root in roots) w.I32(root);
        return w.Bytes();
    }

    private static byte[] Packfile(IReadOnlyList<(uint Hash, string Name)> classes, IReadOnlyList<PackObject> objects, int tailLength)
    {
        var names = new List<byte>();
        var nameOffsets = new List<int>();
        foreach (var (hash, name) in classes)
        {
            nameOffsets.Add(names.Count + 5);
            AppendU32(names, (uint)hash);
            names.Add(0x09);
            names.AddRange(Encoding.ASCII.GetBytes(name));
            names.Add(0);
        }
        PadTo(names, Pad);

        var at = new int[objects.Count];
        var data = new List<byte>();
        for (var i = 0; i < objects.Count; ++i)
        {
            at[i] = data.Count;
            data.AddRange(objects[i].Bytes);
            PadTo(data, 0);
        }

        var locals = new List<byte>();
        var globals = new List<byte>();
        var virtuals = new List<byte>();
        for (var i = 0; i < objects.Count; ++i)
        {
            foreach (var (source, target) in objects[i].Local)
            {
                AppendU32(locals, (uint)(at[i] + source));
                AppendU32(locals, (uint)(at[i] + target));
            }
            foreach (var (source, target) in objects[i].Global)
            {
                AppendU32(globals, (uint)(at[i] + source));
                AppendU32(globals, 2);
                AppendU32(globals, (uint)at[target]);
            }
            AppendU32(virtuals, (uint)at[i]);
            AppendU32(virtuals, 0);
            AppendU32(virtuals, (uint)nameOffsets[ClassIndex(classes, objects[i].ClassName)]);
        }
        PadTo(locals, Pad);
        PadTo(globals, Pad);
        PadTo(virtuals, Pad);

        var tableStart = FileHeader + tailLength + 3 * SectionHeader;
        var namesEnd = tableStart + names.Count;
        var localAbs = namesEnd + data.Count;
        var globalAbs = localAbs + locals.Count;
        var virtualAbs = globalAbs + globals.Count;
        var end = virtualAbs + virtuals.Count;

        var output = new List<byte>(new byte[FileHeader]);
        SetU32(output, 0, Magic0);
        SetU32(output, 4, Magic1);
        SetU32(output, 0x0C, 11);
        output[0x10] = 8;
        output[0x11] = 1;
        output[0x13] = 1;
        SetU32(output, 0x14, 3);
        SetU32(output, 0x18, 2);
        SetU32(output, 0x24, (uint)nameOffsets[ClassIndex(classes, objects[0].ClassName)]);
        const string version = "hk_2014.1.0-r1";
        for (var i = 0; i < version.Length; ++i) output[0x28 + i] = (byte)version[i];
        output[0x28 + version.Length + 1] = Pad;
        SetU32(output, 0x3C, 21u | ((uint)tailLength << 16));
        output.AddRange(new byte[tailLength]);

        AppendSection(output, "__classnames__", tableStart, namesEnd, namesEnd, namesEnd, namesEnd);
        AppendSection(output, "__types__", namesEnd, namesEnd, namesEnd, namesEnd, namesEnd);
        AppendSection(output, "__data__", namesEnd, localAbs, globalAbs, virtualAbs, end);

        output.AddRange(names);
        output.AddRange(data);
        output.AddRange(locals);
        output.AddRange(globals);
        output.AddRange(virtuals);
        return output.ToArray();
    }

    private static int ClassIndex(IReadOnlyList<(uint Hash, string Name)> classes, string name)
    {
        for (var i = 0; i < classes.Count; ++i)
        {
            if (classes[i].Name == name) return i;
        }
        throw new ArgumentException($"object class {name} is not in the packfile class table");
    }

    private static void AppendU32(List<byte> output, uint value)
    {
        for (var shift = 0; shift < 32; shift += 8) output.Add((byte)(value >> shift));
    }

    private static void SetU32(List<byte> output, int at, uint value)
    {
        for (var i = 0; i < 4; ++i) output[at + i] = (byte)(value >> (8 * i));
    }

    private static void PadTo(List<byte> output, byte fill)
    {
        while (output.Count % 16 != 0) output.Add(fill);
    }

    private static void AppendSection(List<byte> output, string name, int start, int locals, int globals, int virtuals, int end)
    {
        var at = output.Count;
        output.AddRange(new byte[SectionHeader]);
        for (var i = 0; i < name.Length; ++i) output[at + i] = (byte)name[i];
        output[at + 0x13] = Pad;
        SetU32(output, at + 0x14, (uint)start);
        SetU32(output, at + 0x18, (uint)(locals - start));
        SetU32(output, at + 0x1C, (uint)(globals - start));
        SetU32(output, at + 0x20, (uint)(virtuals - start));
        SetU32(output, at + 0x24, (uint)(end - start));
        SetU32(output, at + 0x28, (uint)(end - start));
        SetU32(output, at + 0x2C, (uint)(end - start));
        for (var i = 0x30; i < 0x40; ++i) output[at + i] = Pad;
    }
}

public class HeaderReaderTests
{
    private static void Sized(List<byte> bytes, string text, int prefix)
    {
        if (prefix == 1) bytes.Add((byte)text.Length);
        else bytes.AddRange(BitConverter.GetBytes((uint)text.Length));
        bytes.AddRange(Encoding.Latin1.GetBytes(text));
    }

    private static byte[] Fo4Header(params string[] types)
    {
        var bytes = new List<byte>(Encoding.ASCII.GetBytes("Gamebryo File Format, Version 20.2.0.7\n"));
        bytes.AddRange(BitConverter.GetBytes(0x14020007U));
        bytes.Add(1);
        bytes.AddRange(BitConverter.GetBytes(12U));
        bytes.AddRange(BitConverter.GetBytes((uint)types.Length));
        bytes.AddRange(BitConverter.GetBytes(130U));
        Sized(bytes, "a", 1);
        Sized(bytes, "b", 1);
        Sized(bytes, "c", 1);
        Sized(bytes, "d", 1);
        bytes.AddRange(BitConverter.GetBytes((ushort)types.Length));
        foreach (var type in types) Sized(bytes, type, 4);
        return bytes.ToArray();
    }

    [Fact]
    public void NifHeaderListsBlockTypesWithoutParsingBlocks()
    {
        var header = NifHeader.Read(Fo4Header("NiNode", "BSSkin::Instance"));
        Assert.True(header.Readable);
        Assert.Equal(0x14020007U, header.FileVersion);
        Assert.Equal(12U, header.UserVersion);
        Assert.Equal(2U, header.BlockCount);
        Assert.Equal(new[] { "NiNode", "BSSkin::Instance" }, header.BlockTypeNames);
    }

    [Fact]
    public void NifHeaderKeepsNamesReadBeforeATruncation()
    {
        var full = Fo4Header("NiNode", "NiSkinInstance");
        var header = NifHeader.Read(full.AsSpan(0, full.Length - 3));
        Assert.False(header.Readable);
        Assert.Equal(new[] { "NiNode" }, header.BlockTypeNames);
    }

    [Fact]
    public void NifHeaderOfNonNifIsUnreadable()
    {
        Assert.False(NifHeader.Read(Encoding.ASCII.GetBytes("not a nif\n")).Readable);
        Assert.False(NifHeader.Read(ReadOnlySpan<byte>.Empty).Readable);
    }

    private static byte[] Lod(short x, short y, int stride, int min, int max)
    {
        var bytes = new byte[16];
        BinaryPrimitives.WriteInt16LittleEndian(bytes.AsSpan(0), x);
        BinaryPrimitives.WriteInt16LittleEndian(bytes.AsSpan(2), y);
        BinaryPrimitives.WriteInt32LittleEndian(bytes.AsSpan(4), stride);
        BinaryPrimitives.WriteInt32LittleEndian(bytes.AsSpan(8), min);
        BinaryPrimitives.WriteInt32LittleEndian(bytes.AsSpan(12), max);
        return bytes;
    }

    [Fact]
    public void LodSettingsReadsTheSixteenByteRecord()
    {
        Assert.Equal(new LodSettings(-64, -32, 4, 4, 32), LodSettings.Read(Lod(-64, -32, 4, 4, 32)));
    }

    [Fact]
    public void LodSettingsRejectsWrongSizeAndBadRange()
    {
        Assert.False(LodSettings.TryRead(new byte[15], out _));
        Assert.False(LodSettings.TryRead(Lod(0, 0, 4, 8, 4), out _));
        Assert.Throws<RadicleException>(() => LodSettings.Read(Lod(0, 0, 0, 4, 32)));
    }

    [Fact]
    public void NifSkinScanClassifiesBytes()
    {
        Assert.Equal(NifSkinScan.Skin, NifHeader.ScanSkin(Fo4Header("BSFadeNode", "BSTriShape", "BSSkin::Instance")));
        Assert.Equal(NifSkinScan.Skin, NifHeader.ScanSkin(Fo4Header("NiSkinInstance")));
        Assert.Equal(NifSkinScan.Skin, NifHeader.ScanSkin(Fo4Header("BSDismemberSkinInstance")));
        Assert.Equal(NifSkinScan.NoSkin, NifHeader.ScanSkin(Fo4Header("BSFadeNode", "BSSkin::BoneData", "BSSkin::Instance2")));
        Assert.Equal(NifSkinScan.NoSkin, NifHeader.ScanSkin(Fo4Header("NiNode", "\0BSSkin::Instance")));
        Assert.Equal(NifSkinScan.Skin, NifHeader.ScanSkin(Fo4Header("NiNode", "BSSkin::Instance\0junk")));
    }

    [Fact]
    public void NifSkinScanOfEmptyOrBrokenInputIsUnknown()
    {
        Assert.Equal(NifSkinScan.Unknown, NifHeader.ScanSkin(ReadOnlySpan<byte>.Empty));
        Assert.Equal(NifSkinScan.Unknown, NifHeader.ScanSkin(new byte[] { 0, 1, 2 }));
        Assert.Equal(NifSkinScan.Unknown, NifHeader.ScanSkin(Encoding.ASCII.GetBytes("not a nif\n")));
        var plain = Fo4Header("NiNode", "BSTriShape");
        Assert.Equal(NifSkinScan.NoSkin, NifHeader.ScanSkin(plain));
        for (var length = 0; length < plain.Length; length++)
            Assert.Equal(NifSkinScan.Unknown, NifHeader.ScanSkin(plain.AsSpan(0, length)));
        var skin = Fo4Header("BSSkin::Instance", "BSTriShape");
        Assert.Equal(NifSkinScan.Skin, NifHeader.ScanSkin(skin.AsSpan(0, skin.Length - 8)));
    }

    [Fact]
    public void NifSkinScanReadsAFileAndAMissingFileIsUnknown()
    {
        var root = Path.Combine(Path.GetTempPath(), "radicle-skinscan-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            Assert.Equal(NifSkinScan.Unknown, NifHeader.ScanSkin(Path.Combine(root, "missing.nif")));
            var skin = Path.Combine(root, "skin.nif");
            var plain = Path.Combine(root, "plain.nif");
            File.WriteAllBytes(skin, Fo4Header("NiNode", "BSSkin::Instance"));
            File.WriteAllBytes(plain, Fo4Header("NiNode", "BSTriShape"));
            Assert.Equal(NifSkinScan.Skin, NifHeader.ScanSkin(skin));
            Assert.Equal(NifSkinScan.NoSkin, NifHeader.ScanSkin(plain));
        }
        finally { Directory.Delete(root, true); }
    }

    [Fact]
    public void NifSkinScanReadsOnlyTheHeaderOfALargeStream()
    {
        var big = new byte[1 << 20];
        Fo4Header("NiNode", "BSSkin::Instance").CopyTo(big, 0);
        Assert.Equal(NifSkinScan.Skin, NifHeader.ScanSkin(new MemoryStream(big)));
        Assert.Equal(NifSkinScan.Unknown, NifHeader.ScanSkin(new MemoryStream()));
    }

    [Fact]
    public void NifSkinScanRetriesTheWholeStreamWhenTheHeaderOutgrowsTheWindow()
    {
        var types = new List<string>();
        for (var i = 0; i < 300; i++) types.Add(new string('A', 1000));
        types.Add("NiSkinInstance");
        var bytes = Fo4Header(types.ToArray());
        Assert.True(bytes.Length > 256 * 1024);
        Assert.Equal(NifSkinScan.Skin, NifHeader.ScanSkin(new MemoryStream(bytes)));
        types[^1] = "NiNode";
        Assert.Equal(NifSkinScan.NoSkin, NifHeader.ScanSkin(new MemoryStream(Fo4Header(types.ToArray()))));
    }
}
