using System.Collections.Generic;
using System.Text;
using System;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public enum MaterialFormat
{
    Bgsm = 0,
    Bgem = 1,
}

public enum MaterialFieldType
{
    Bool = 0,
    U8 = 1,
    U32 = 2,
    F32 = 3,
    Color3 = 4,
    String = 5,
}

public readonly record struct MaterialField(string Name, MaterialFieldType Type);

public readonly record struct MaterialColor(float R, float G, float B);

public sealed class MaterialFile : IDisposable
{
    private readonly MaterialFileHandle _handle;

    private MaterialFile(IntPtr handle, MaterialFormat format, uint version, IReadOnlyList<MaterialField> fields)
    {
        _handle = new MaterialFileHandle(handle);
        Format = format;
        Version = version;
        Fields = fields;
    }

    public MaterialFormat Format { get; }

    public uint Version { get; }

    public IReadOnlyList<MaterialField> Fields { get; }

    public static unsafe MaterialFile FromBytes(ReadOnlySpan<byte> bytes)
    {
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.MaterialFileRead(bytes.IsEmpty ? null : pointer, (nuint)bytes.Length, &handle));
        }
        return Snapshot(handle);
    }

    public unsafe byte[] ToBytes()
    {
        using var use = Use();
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.MaterialFileWrite(use.Pointer, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    }

    public unsafe bool GetBool(string name)
    {
        using var use = Use();
        byte value = 0;
        Call.Check(RadicleNative.MaterialFileGetBool(use.Pointer, name, &value));
        return value != 0;
    }

    public unsafe byte GetU8(string name)
    {
        using var use = Use();
        byte value = 0;
        Call.Check(RadicleNative.MaterialFileGetU8(use.Pointer, name, &value));
        return value;
    }

    public unsafe uint GetU32(string name)
    {
        using var use = Use();
        uint value = 0;
        Call.Check(RadicleNative.MaterialFileGetU32(use.Pointer, name, &value));
        return value;
    }

    public unsafe float GetF32(string name)
    {
        using var use = Use();
        float value = 0;
        Call.Check(RadicleNative.MaterialFileGetF32(use.Pointer, name, &value));
        return value;
    }

    public unsafe MaterialColor GetColor(string name)
    {
        using var use = Use();
        Native.MaterialColor3 raw = default;
        Call.Check(RadicleNative.MaterialFileGetColor3(use.Pointer, name, &raw));
        return new MaterialColor(raw.R, raw.G, raw.B);
    }

    public unsafe string GetText(string name)
    {
        using var use = Use();
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.MaterialFileGetString(use.Pointer, name, &bytes, &size));
        return Encoding.Latin1.GetString(Call.TakeBytes(bytes, size));
    }

    public void SetBool(string name, bool value)
    {
        using var use = Use();
        Call.Check(RadicleNative.MaterialFileSetBool(use.Pointer, name, value ? (byte)1 : (byte)0));
    }

    public void SetU8(string name, byte value)
    {
        using var use = Use();
        Call.Check(RadicleNative.MaterialFileSetU8(use.Pointer, name, value));
    }

    public void SetU32(string name, uint value)
    {
        using var use = Use();
        Call.Check(RadicleNative.MaterialFileSetU32(use.Pointer, name, value));
    }

    public void SetF32(string name, float value)
    {
        using var use = Use();
        Call.Check(RadicleNative.MaterialFileSetF32(use.Pointer, name, value));
    }

    public unsafe void SetColor(string name, MaterialColor value)
    {
        using var use = Use();
        var raw = new Native.MaterialColor3 { R = value.R, G = value.G, B = value.B };
        Call.Check(RadicleNative.MaterialFileSetColor3(use.Pointer, name, &raw));
    }

    public unsafe void SetText(string name, string text)
    {
        using var use = Use();
        var bytes = Encoding.Latin1.GetBytes(text);
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.MaterialFileSetString(use.Pointer, name, pointer, (nuint)bytes.Length));
        }
    }

    public void Dispose() => _handle.Dispose();

    private HandleUse Use() => new(_handle, nameof(MaterialFile));

    private static unsafe MaterialFile Snapshot(IntPtr handle)
    {
        try
        {
            Native.MaterialFormat rawFormat = default;
            Call.Check(RadicleNative.MaterialFileFormat(handle, &rawFormat));

            uint version = 0;
            Call.Check(RadicleNative.MaterialFileVersion(handle, &version));

            nuint count = 0;
            Call.Check(RadicleNative.MaterialFileFieldCount(handle, &count));
            var fields = new List<MaterialField>(checked((int)count));
            for (var index = 0; index < checked((int)count); ++index)
            {
                byte* name = null;
                nuint nameSize = 0;
                Call.Check(RadicleNative.MaterialFileFieldName(handle, (nuint)index, &name, &nameSize));
                Native.MaterialFieldType rawType = default;
                Call.Check(RadicleNative.MaterialFileFieldType(handle, (nuint)index, &rawType));
                fields.Add(new MaterialField(Encoding.Latin1.GetString(Call.TakeBytes(name, nameSize)), (MaterialFieldType)rawType));
            }

            return new MaterialFile(handle, (MaterialFormat)rawFormat, version, fields);
        }
        catch
        {
            RadicleNative.MaterialFileDestroy(handle);
            throw;
        }
    }
}

public sealed record UvdInfo(uint StoredCrc, bool CrcMatches, string Banner);

public static class PrevisFiles
{
    public static unsafe PrevisCdxRow[] ReadCdx(ReadOnlySpan<byte> bytes)
    {
        fixed (byte* data = bytes)
        {
            nuint count = 0;
            Call.Check(RadicleNative.PrevisCdxRows(data, (nuint)bytes.Length, null, 0, &count));
            var rows = new PrevisCdxRow[checked((int)count)];
            fixed (PrevisCdxRow* output = rows)
            {
                Call.Check(RadicleNative.PrevisCdxRows(data, (nuint)bytes.Length, output, count, &count));
            }
            return rows;
        }
    }

    public static unsafe UvdInfo ReadUvd(ReadOnlySpan<byte> bytes)
    {
        PrevisUvdHeader header;
        fixed (byte* data = bytes)
        {
            Call.Check(RadicleNative.PrevisUvdRead(data, (nuint)bytes.Length, &header));
        }
        var banner = Encoding.Latin1.GetString(bytes.Slice((int)header.BannerOffset, (int)header.BannerSize));
        return new UvdInfo(header.StoredCrc, header.CrcMatches != 0, banner);
    }
}

public static class SeqFile
{
    /// <summary>Invariant: the entries of a .seq (a plugin's start-game-enabled quests) are raw FormIDs in file order, never resolved against a load order.</summary>
    public static unsafe uint[] Parse(ReadOnlySpan<byte> bytes)
    {
        if (bytes.IsEmpty) return [];
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.SeqParse(pointer, (nuint)bytes.Length, &handle));
        }
        using var seq = new SeqHandle(handle);
        nuint count = 0;
        Call.Check(RadicleNative.SeqEntryCount(handle, &count));
        var entries = new uint[checked((int)count)];
        for (var index = 0; index < entries.Length; ++index)
        {
            uint formId = 0;
            Call.Check(RadicleNative.SeqEntryFormId(handle, (nuint)index, &formId));
            entries[index] = formId;
        }
        return entries;
    }
}

public sealed record NifParticleBlockInfo(int Block, string Type, string Name, string Text,
                                          IReadOnlyDictionary<string, double[]> Fields)
{
    public double Number(string name) => Fields[name][0];

    public int Ref(string name) => checked((int)Fields[name][0]);
}

public static unsafe class NifParticles
{
    public static IReadOnlyList<NifParticleBlockInfo> Read(ReadOnlySpan<byte> bytes)
    {
        if (bytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(bytes));
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.NifParticlesRead(pointer, (nuint)bytes.Length, &handle));
        }
        try
        {
            nuint count = 0;
            Call.Check(RadicleNative.NifParticlesCount(handle, &count));
            var blocks = new List<NifParticleBlockInfo>(checked((int)count));
            for (nuint i = 0; i < count; ++i) blocks.Add(ReadBlock(handle, i));
            return blocks;
        }
        finally
        {
            RadicleNative.NifParticlesDestroy(handle);
        }
    }

    private static NifParticleBlockInfo ReadBlock(IntPtr handle, nuint index)
    {
        NifParticleBlock block;
        Call.Check(RadicleNative.NifParticlesBlock(handle, index, &block));
        var fields = new Dictionary<string, double[]>(checked((int)block.FieldCount));
        for (nuint i = 0; i < block.FieldCount; ++i)
        {
            NifParticleField field;
            Call.Check(RadicleNative.NifParticlesField(handle, index, i, &field));
            fields[Utf8.Read(field.Name)!] = field.Count == 0
                ? Array.Empty<double>()
                : new ReadOnlySpan<double>((void*)field.Values, checked((int)field.Count)).ToArray();
        }
        return new NifParticleBlockInfo(checked((int)block.Block), Utf8.Read(block.Type)!, Utf8.Read(block.Name)!,
                                        Utf8.Read(block.Text)!, fields);
    }
}

public sealed class NifCollisionOwnerInfo
{
    public required int OwnerBlock { get; init; }

    public required ushort Flags { get; init; }

    public required uint BodyId { get; init; }

    public required int TargetBlock { get; init; }

    public required int TargetNodeIndex { get; init; }

    public NifNode? TargetNode { get; init; }

    // Invariant: the target node chain without the root, in engine axes and metres; identity when the target is not a node or is the root.
    public PlainCollisionTransform Transform { get; init; } = PlainCollisionTransform.Identity;
}

internal static class NifCollisionOwners
{
    // Invariant: one entry per bhkNPCollisionObject naming the system, in block order.
    internal static unsafe NifCollisionOwnerInfo[] Read(IntPtr handle, nuint system, NifNode[] nodes)
    {
        nuint ownerCount = 0;
        Call.Check(RadicleNative.NifCollisionOwnerCount(handle, system, &ownerCount));
        var owners = new NifCollisionOwnerInfo[checked((int)ownerCount)];
        for (var at = 0; at < owners.Length; ++at)
        {
            NifCollisionOwner entry;
            Call.Check(RadicleNative.NifCollisionOwnerRead(handle, system, (nuint)at, &entry));
            owners[at] = new NifCollisionOwnerInfo {
                OwnerBlock = entry.OwnerBlock,
                Flags = entry.Flags,
                BodyId = entry.BodyId,
                TargetBlock = entry.TargetBlock,
                TargetNodeIndex = entry.TargetNode,
                TargetNode = entry.TargetNode >= 0 && entry.TargetNode < nodes.Length ? nodes[entry.TargetNode] : null,
                Transform = ReadTransform(handle, system, (nuint)at),
            };
        }
        return owners;
    }

    private static unsafe PlainCollisionTransform ReadTransform(IntPtr handle, nuint system, nuint owner)
    {
        var translation = stackalloc float[3];
        var rotation = stackalloc float[9];
        float scale = 1f;
        Call.Check(RadicleNative.NifCollisionOwnerTransform(handle, system, owner, translation, rotation, &scale));
        return PlainCollisionTransform.FromBuffers(translation, rotation, scale);
    }
}
