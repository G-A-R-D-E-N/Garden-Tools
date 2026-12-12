using System;
using System.Collections.Generic;
using System.Numerics;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public enum NifConnectPointResolution
{
    Local = 0,
    Resolved = 1,
    Unresolved = 2,
    Ambiguous = 3,
}

// Invariant: Rotation is w, x, y, z; WorldPosition equals Translation when Resolution is Unresolved or Ambiguous.
public sealed record NifConnectPointInfo(
    int Block, string BlockName, string Parent, string Name, float[] Rotation, Vector3 Translation, float Scale,
    Vector3 WorldPosition, NifConnectPointResolution Resolution, bool IsCpa);

public sealed record NifConnectPointSet(IReadOnlyList<NifConnectPointInfo> Points, IReadOnlyList<string> ChildTargets, bool HasSkinnedChildren);

public static unsafe class NifConnectPoints
{
    // Invariant: covers every BSConnectPoint::Parents block (workshop CPA included) and every BSConnectPoint::Children block, in block order.
    public static NifConnectPointSet Read(ReadOnlySpan<byte> nifBytes)
    {
        if (nifBytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(nifBytes));
        IntPtr nif = IntPtr.Zero;
        fixed (byte* pointer = nifBytes)
        {
            Call.Check(RadicleNative.NifRead(pointer, (nuint)nifBytes.Length, &nif));
        }
        try
        {
            NifConnectPointList* list = null;
            Call.Check(RadicleNative.NifConnectPointsDecode(nif, &list));
            try
            {
                return ReadList(list);
            }
            finally
            {
                RadicleNative.NifConnectPointsFree(list);
            }
        }
        finally
        {
            RadicleNative.NifDestroy(nif);
        }
    }

    private static NifConnectPointSet ReadList(NifConnectPointList* list)
    {
        var points = new NifConnectPointInfo[checked((int)list->PointCount)];
        var rows = (NifConnectPoint*)(void*)list->Points;
        for (var index = 0; index < points.Length; ++index)
        {
            var row = rows + index;
            points[index] = new NifConnectPointInfo(
                checked((int)row->Block), Utf8.Read(row->BlockName) ?? string.Empty, Utf8.Read(row->Parent) ?? string.Empty,
                Utf8.Read(row->Name) ?? string.Empty, new[] { row->Rotation[0], row->Rotation[1], row->Rotation[2], row->Rotation[3] },
                new Vector3(row->Translation[0], row->Translation[1], row->Translation[2]), row->Scale,
                new Vector3(row->WorldPosition[0], row->WorldPosition[1], row->WorldPosition[2]),
                (NifConnectPointResolution)(int)row->Resolution, row->IsCpa != 0);
        }
        var targets = new string[checked((int)list->ChildTargetCount)];
        var names = (IntPtr*)(void*)list->ChildTargets;
        for (var index = 0; index < targets.Length; ++index) targets[index] = Utf8.Read(names[index]) ?? string.Empty;
        return new NifConnectPointSet(points, targets, list->HasSkinnedChildren != 0);
    }
}

public enum NifEmitterKind
{
    Box = 0,
    Cylinder = 1,
    Sphere = 2,
    Mesh = 3,
}

// Invariant: Target and EmitterObject are block references, -1 when unused or absent; MeshBlocks is only filled for Mesh emitters.
public sealed record NifParticleEmitter(
    NifEmitterKind Kind, int Block, string Name, uint Order, int Target, bool Active, float Speed, float SpeedVariation,
    float Declination, float DeclinationVariation, float PlanarAngle, float PlanarAngleVariation, Vector4 InitialColor,
    float InitialRadius, float RadiusVariation, float LifeSpan, float LifeSpanVariation, int EmitterObject, float Width,
    float Height, float Depth, float Radius, uint InitialVelocityType, uint EmissionType, Vector3 EmissionAxis,
    IReadOnlyList<int> MeshBlocks);

public static unsafe class NifParticleEmitters
{
    // Invariant: one entry per NiPSys box, cylinder, sphere and mesh emitter block, in NIF order.
    public static IReadOnlyList<NifParticleEmitter> Read(ReadOnlySpan<byte> nifBytes)
    {
        if (nifBytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(nifBytes));
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = nifBytes)
        {
            Call.Check(RadicleNative.NifParticlesRead(pointer, (nuint)nifBytes.Length, &handle));
        }
        try
        {
            nuint count = 0;
            Call.Check(RadicleNative.NifParticlesEmitterCount(handle, &count));
            var emitters = new List<NifParticleEmitter>(checked((int)count));
            for (nuint index = 0; index < count; ++index) emitters.Add(ReadEmitter(handle, index));
            return emitters;
        }
        finally
        {
            RadicleNative.NifParticlesDestroy(handle);
        }
    }

    private static NifParticleEmitter ReadEmitter(IntPtr handle, nuint index)
    {
        NifParticleEmitterInfo info;
        Call.Check(RadicleNative.NifParticlesEmitter(handle, index, &info));
        var meshBlocks = new int[checked((int)info.EmitterMeshCount)];
        for (var mesh = 0; mesh < meshBlocks.Length; ++mesh)
        {
            int block = -1;
            Call.Check(RadicleNative.NifParticlesEmitterMesh(handle, index, (nuint)mesh, &block));
            meshBlocks[mesh] = block;
        }
        return new NifParticleEmitter(
            (NifEmitterKind)(int)info.Kind, checked((int)info.Block), Utf8.Read(info.Name) ?? string.Empty, info.Order, info.Target,
            info.Active != 0, info.Speed, info.SpeedVariation, info.Declination, info.DeclinationVariation, info.PlanarAngle,
            info.PlanarAngleVariation, new Vector4(info.InitialColor[0], info.InitialColor[1], info.InitialColor[2], info.InitialColor[3]),
            info.InitialRadius, info.RadiusVariation, info.LifeSpan, info.LifeSpanVariation, info.EmitterObject, info.Width,
            info.Height, info.Depth, info.Radius, info.InitialVelocityType, info.EmissionType,
            new Vector3(info.EmissionAxis[0], info.EmissionAxis[1], info.EmissionAxis[2]), meshBlocks);
    }
}
