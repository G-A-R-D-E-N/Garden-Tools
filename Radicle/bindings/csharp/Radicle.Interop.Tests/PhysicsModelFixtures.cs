using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Text;

namespace Radicle.Interop.Tests;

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
