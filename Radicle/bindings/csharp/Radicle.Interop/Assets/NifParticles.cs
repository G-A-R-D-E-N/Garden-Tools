using System;
using System.Collections.Generic;
using Radicle.Interop.Native;

namespace Radicle.Interop;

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
