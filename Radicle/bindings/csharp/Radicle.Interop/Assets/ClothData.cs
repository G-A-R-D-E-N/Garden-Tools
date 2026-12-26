using System;
using System.Collections.Generic;
using System.Numerics;
using Radicle.Interop.Native;

namespace Radicle.Interop;

// Invariant: Transform is 16 floats, 4 rows of 4; ShapeObject is null when the collidable has no linked shape.
public sealed record ClothCollidable(int ObjectIndex, string Name, float[] Transform, float PinchDetectionRadius, long? ShapeObject);

public sealed record HavokClothCapsule(int ObjectIndex, Vector3 Start, Vector3 End, Vector3 Direction, float Radius, float CapLengthSquaredInverse);

public sealed record ClothTaperedCapsule(int ObjectIndex, float SmallRadius, float BigRadius, float Length, float Depth);

public sealed record ClothSimMesh(
    int ObjectIndex, string Name, Vector3 Gravity, float GlobalDampingPerSecond, float CollisionTolerance, uint SubSteps,
    bool PinchDetectionEnabled, bool LandscapeCollisionEnabled, bool TransferMotionEnabled, uint ParticleCount,
    float TotalMass, uint MaxCollisionPairs, float MaxParticleRadius, bool DoNormals,
    ushort[] FixedParticles, ushort[] TriangleIndices);

public sealed record ClothBuffer(int ObjectIndex, string Name, string ClassName, int Type, int SubType, uint NumVertices, uint NumTriangles);

public sealed record NifClothBlock(int Block, ClothData Cloth);

public sealed record ClothData(
    IReadOnlyList<ClothCollidable> Collidables,
    IReadOnlyList<HavokClothCapsule> Capsules,
    IReadOnlyList<ClothTaperedCapsule> TaperedCapsules,
    IReadOnlyList<string> BoneNames,
    IReadOnlyList<ClothSimMesh> SimMeshes,
    IReadOnlyList<ClothBuffer> Buffers)
{
    public static unsafe ClothData FromPackfile(ReadOnlySpan<byte> bytes)
    {
        if (bytes.IsEmpty) throw new ArgumentException("a cloth packfile needs bytes", nameof(bytes));
        IntPtr cloth = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.ClothReadPackfile(pointer, (nuint)bytes.Length, &cloth));
        }
        try
        {
            return Read(cloth);
        }
        finally
        {
            RadicleNative.ClothDestroy(cloth);
        }
    }

    // Invariant: one entry per BSClothExtraData block, in block order; empty when the NIF holds none.
    public static unsafe IReadOnlyList<NifClothBlock> FromNif(ReadOnlySpan<byte> nifBytes)
    {
        if (nifBytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(nifBytes));
        IntPtr nif = IntPtr.Zero;
        fixed (byte* pointer = nifBytes)
        {
            Call.Check(RadicleNative.NifRead(pointer, (nuint)nifBytes.Length, &nif));
        }
        try
        {
            nuint count = 0;
            Call.Check(RadicleNative.NifClothBlockCount(nif, &count));
            var blocks = new List<NifClothBlock>(checked((int)count));
            for (nuint index = 0; index < count; ++index)
            {
                uint block = 0;
                Call.Check(RadicleNative.NifClothBlockAt(nif, index, &block));
                IntPtr cloth = IntPtr.Zero;
                Call.Check(RadicleNative.ClothReadFromNif(nif, block, &cloth));
                try
                {
                    blocks.Add(new NifClothBlock(checked((int)block), Read(cloth)));
                }
                finally
                {
                    RadicleNative.ClothDestroy(cloth);
                }
            }
            return blocks;
        }
        finally
        {
            RadicleNative.NifDestroy(nif);
        }
    }

    public static unsafe string Describe(ReadOnlySpan<byte> nifBytes, int clothIndex, string? opsJson = null)
    {
        if (nifBytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(nifBytes));
        ArgumentOutOfRangeException.ThrowIfNegative(clothIndex);
        IntPtr nif = IntPtr.Zero;
        fixed (byte* pointer = nifBytes)
        {
            Call.Check(RadicleNative.NifRead(pointer, (nuint)nifBytes.Length, &nif));
        }
        try
        {
            byte* outBytes = null;
            nuint outSize = 0;
            Call.Check(RadicleNative.NifClothDescribe(nif, (nuint)clothIndex, opsJson ?? "{\"ops\":[]}", &outBytes, &outSize));
            return Call.TakeText(outBytes, outSize);
        }
        finally
        {
            RadicleNative.NifDestroy(nif);
        }
    }

    public static unsafe string Simulate(ReadOnlySpan<byte> nifBytes, int clothIndex, string? opsJson = null, string? optionsJson = null)
    {
        if (nifBytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(nifBytes));
        ArgumentOutOfRangeException.ThrowIfNegative(clothIndex);
        IntPtr nif = IntPtr.Zero;
        fixed (byte* pointer = nifBytes)
        {
            Call.Check(RadicleNative.NifRead(pointer, (nuint)nifBytes.Length, &nif));
        }
        try
        {
            byte* outBytes = null;
            nuint outSize = 0;
            Call.Check(RadicleNative.NifClothSimulate(nif, (nuint)clothIndex, opsJson ?? "{\"ops\":[]}", optionsJson ?? "{}", &outBytes, &outSize));
            return Call.TakeText(outBytes, outSize);
        }
        finally
        {
            RadicleNative.NifDestroy(nif);
        }
    }

    private static unsafe ClothData Read(IntPtr cloth)
    {
        ClothSummary summary;
        Call.Check(RadicleNative.ClothReadSummary(cloth, &summary));
        return new ClothData(
            Fill(summary.CollidableCount, index => ReadCollidable(cloth, index)),
            Fill(summary.CapsuleCount, index => ReadCapsule(cloth, index)),
            Fill(summary.TaperedCapsuleCount, index => ReadTaperedCapsule(cloth, index)),
            Fill(summary.BoneCount, index => ClothText.Take(cloth, index, RadicleNative.ClothBoneName)),
            Fill(summary.SimMeshCount, index => ReadSimMesh(cloth, index)),
            Fill(summary.BufferCount, index => ReadBuffer(cloth, index)));
    }

    private static T[] Fill<T>(nuint count, Func<nuint, T> read)
    {
        var rows = new T[checked((int)count)];
        for (var index = 0; index < rows.Length; ++index) rows[index] = read((nuint)index);
        return rows;
    }

    private static unsafe ClothCollidable ReadCollidable(IntPtr cloth, nuint index)
    {
        ClothCollidableInfo info;
        Call.Check(RadicleNative.ClothCollidableRead(cloth, index, &info));
        var transform = new float[16];
        for (var i = 0; i < transform.Length; ++i) transform[i] = info.Transform[i];
        return new ClothCollidable(checked((int)info.Object), ClothText.Take(cloth, index, RadicleNative.ClothCollidableName), transform,
                                   info.PinchDetectionRadius, info.ShapeObject < 0 ? null : (long?)info.ShapeObject);
    }

    private static unsafe HavokClothCapsule ReadCapsule(IntPtr cloth, nuint index)
    {
        ClothCapsuleInfo info;
        Call.Check(RadicleNative.ClothCapsuleRead(cloth, index, &info));
        return new HavokClothCapsule(checked((int)info.Object), new Vector3(info.Start[0], info.Start[1], info.Start[2]),
                                new Vector3(info.End[0], info.End[1], info.End[2]), new Vector3(info.Dir[0], info.Dir[1], info.Dir[2]),
                                info.Radius, info.CapLenSqrInv);
    }

    private static unsafe ClothTaperedCapsule ReadTaperedCapsule(IntPtr cloth, nuint index)
    {
        ClothTaperedCapsuleInfo info;
        Call.Check(RadicleNative.ClothTaperedCapsuleRead(cloth, index, &info));
        return new ClothTaperedCapsule(checked((int)info.Object), info.SmallRadius, info.BigRadius, info.Length, info.Depth);
    }

    private static unsafe ClothSimMesh ReadSimMesh(IntPtr cloth, nuint index)
    {
        ClothSimMeshInfo info;
        Call.Check(RadicleNative.ClothSimMeshRead(cloth, index, &info));
        ushort* fixedValues = null;
        nuint fixedCount = 0;
        Call.Check(RadicleNative.ClothSimMeshFixedParticles(cloth, index, &fixedValues, &fixedCount));
        var fixedParticles = Call.TakeTriangles(fixedValues, fixedCount);
        ushort* triangleValues = null;
        nuint triangleCount = 0;
        Call.Check(RadicleNative.ClothSimMeshTriangleIndices(cloth, index, &triangleValues, &triangleCount));
        var triangleIndices = Call.TakeTriangles(triangleValues, triangleCount);
        return new ClothSimMesh(
            checked((int)info.Object), ClothText.Take(cloth, index, RadicleNative.ClothSimMeshName),
            new Vector3(info.Gravity[0], info.Gravity[1], info.Gravity[2]), info.GlobalDampingPerSecond, info.CollisionTolerance,
            info.SubSteps, info.PinchDetectionEnabled != 0, info.LandscapeCollisionEnabled != 0, info.TransferMotionEnabled != 0,
            info.ParticleCount, info.TotalMass, info.MaxCollisionPairs, info.MaxParticleRadius, info.DoNormals != 0,
            fixedParticles, triangleIndices);
    }

    private static unsafe ClothBuffer ReadBuffer(IntPtr cloth, nuint index)
    {
        ClothBufferInfo info;
        Call.Check(RadicleNative.ClothBufferRead(cloth, index, &info));
        return new ClothBuffer(checked((int)info.Object), ClothText.Take(cloth, index, RadicleNative.ClothBufferName),
                               ClothText.Take(cloth, index, RadicleNative.ClothBufferClassName), info.Type, info.SubType,
                               info.NumVertices, info.NumTriangles);
    }
}

internal static unsafe class ClothText
{
    public delegate Status Reader(IntPtr handle, nuint index, byte** bytes, nuint* size);

    public static string Take(IntPtr handle, nuint index, Reader read)
    {
        byte* bytes = null;
        nuint size = 0;
        Call.Check(read(handle, index, &bytes, &size));
        return Call.TakeText(bytes, size);
    }
}

public readonly record struct ClothProfileBone(string Name, double ScaleX, double ScaleY, double ScaleZ);

public sealed unsafe class ClothProfile : IDisposable
{
    private sealed class ClothProfileHandle(IntPtr h) : OwnedHandle(h, RadicleNative.ClothProfileDestroy);

    private readonly ClothProfileHandle _handle;

    private ClothProfile(IntPtr handle) => _handle = new ClothProfileHandle(handle);

    private HandleUse Use() => new(_handle, nameof(ClothProfile));

    public static string PathForOutfit(string outfitNif)
    {
        ArgumentNullException.ThrowIfNull(outfitNif);
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.ClothProfilePath(outfitNif, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public static ClothProfile Parse(string json)
    {
        ArgumentNullException.ThrowIfNull(json);
        IntPtr handle = IntPtr.Zero;
        Call.Check(RadicleNative.ClothProfileParse(json, &handle));
        return new ClothProfile(handle);
    }

    public int BoneCount
    {
        get
        {
            using var use = Use();
            nuint count = 0;
            Call.Check(RadicleNative.ClothProfileBoneCount(use.Pointer, &count));
            return checked((int)count);
        }
    }

    public ClothProfileBone ReadBone(int index)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(index);
        using var use = Use();
        nuint count = 0;
        Call.Check(RadicleNative.ClothProfileBoneCount(use.Pointer, &count));
        if ((nuint)index >= count) throw new ArgumentOutOfRangeException(nameof(index));
        return ReadBoneAt(use.Pointer, (nuint)index);
    }

    public IReadOnlyList<ClothProfileBone> ReadBones()
    {
        using var use = Use();
        nuint count = 0;
        Call.Check(RadicleNative.ClothProfileBoneCount(use.Pointer, &count));
        var bones = new ClothProfileBone[checked((int)count)];
        for (nuint index = 0; index < count; ++index)
        {
            bones[index] = ReadBoneAt(use.Pointer, index);
        }
        return bones;
    }

    public string Serialize()
    {
        using var use = Use();
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.ClothProfileSerialize(use.Pointer, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public void Dispose() => _handle.Dispose();

    private static ClothProfileBone ReadBoneAt(IntPtr profile, nuint index)
    {
        ClothProfileBoneInfo info;
        Call.Check(RadicleNative.ClothProfileBoneRead(profile, index, &info));
        var name = ClothText.Take(profile, index, RadicleNative.ClothProfileBoneName);
        return new ClothProfileBone(name, info.ScaleX, info.ScaleY, info.ScaleZ);
    }
}
