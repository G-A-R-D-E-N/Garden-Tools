using System;
using System.Collections.Generic;
using System.Linq;
using Radicle.Interop.Native;

namespace Radicle.Interop;

using Numerics = System.Numerics;

public enum HkxAnimationKind
{
    Interleaved = 0,
    Spline = 1,
    View = 2,
    Lossless = 3,
    Predictive = 4,
    Quantized = 5,
}

public sealed class HkxBone
{
    public required string Name { get; init; }

    public required int ParentIndex { get; init; }

    public required Numerics.Vector3 Translation { get; init; }

    public required Numerics.Quaternion Rotation { get; init; }

    public required Numerics.Vector3 Scale { get; init; }

    public bool LockTranslation { get; init; }
}

public readonly record struct HkxLocalFrame(short BoneIndex, bool HasFrame);

public readonly record struct HkxPartition(string? Name, short StartBoneIndex, short BoneCount);

public sealed class HkxSkeleton
{
    public required string Name { get; init; }

    public required HkxBone[] Bones { get; init; }

    public float[] ReferenceFloats { get; init; } = Array.Empty<float>();

    public string?[] FloatSlots { get; init; } = Array.Empty<string?>();

    public HkxLocalFrame[] LocalFrames { get; init; } = Array.Empty<HkxLocalFrame>();

    public HkxPartition[] Partitions { get; init; } = Array.Empty<HkxPartition>();
}

public sealed class HkxAnimationTrack
{
    public required Numerics.Vector3[] Translations { get; init; }

    public required Numerics.Quaternion[] Rotations { get; init; }

    public required Numerics.Vector3[] Scales { get; init; }

    public required bool[] TranslationAnimated { get; init; }

    public required bool RotationAnimated { get; init; }

    public required bool[] ScaleAnimated { get; init; }
}

public sealed class HkxAnnotation
{
    public required float Time { get; init; }

    public required string Text { get; init; }
}

public sealed class HkxAnnotationTrack
{
    public required string Name { get; init; }

    public required HkxAnnotation[] Annotations { get; init; }
}

public sealed class HkxAnimation
{
    public required HkxAnimationKind Kind { get; init; }

    public required string ClassName { get; init; }

    public required int Type { get; init; }

    public required float Duration { get; init; }

    public required int FrameCount { get; init; }

    public required float FrameDuration { get; init; }

    public required int FloatTrackCount { get; init; }

    public required int BlockCount { get; init; }

    public required int MaxFramesPerBlock { get; init; }

    public required float BlockDuration { get; init; }

    public required HkxAnimationTrack[] Tracks { get; init; }

    public required HkxAnnotationTrack[] AnnotationTracks { get; init; }

    public required float[] FloatTracks { get; init; }
}

public sealed class HkxBinding
{
    public required string OriginalSkeletonName { get; init; }

    public required long? AnimationOffset { get; init; }

    public required short[] TransformTrackToBoneIndices { get; init; }

    public required short[] FloatTrackToFloatSlotIndices { get; init; }

    public required short[] PartitionIndices { get; init; }

    public required int BlendHint { get; init; }
}

public enum HkxMotionKind
{
    None = 0,
    Default = 1,
    Unsupported = 2,
}

public sealed class HkxMotion
{
    public required HkxMotionKind Kind { get; init; }

    public required float Duration { get; init; }

    public required Numerics.Vector3 Up { get; init; }

    public required Numerics.Vector3 Forward { get; init; }

    public required Numerics.Vector4[] Samples { get; init; }

    public required Numerics.Vector3 NetTranslation { get; init; }

    public required float NetTurnRadians { get; init; }

    public required float MeanPlanarSpeed { get; init; }

    public required float MeanTurnRate { get; init; }
}

public sealed class HkxProject
{
    public required string[] CharacterFilenames { get; init; }
}

public sealed class HkxCharacter
{
    public required string BehaviorFilename { get; init; }

    public required string RigName { get; init; }

    public required string[] Animations { get; init; }
}

public sealed record HkxChainLink(string Role, string Declared, string Resolved, string Source, bool Exists, bool Blocked,
                                  string Note);

public sealed class HkxProjectChain
{
    public required string Root { get; init; }

    public required HkxChainLink[] Links { get; init; }

    public required HkxChainLink[] Animations { get; init; }

    public required string[] Problems { get; init; }

    public required string[] Warnings { get; init; }

    public HkxChainLink? LinkOf(string role) =>
        Links.FirstOrDefault(link => string.Equals(link.Role, role, StringComparison.OrdinalIgnoreCase));

    public static unsafe HkxProjectChain Resolve(AssetResolver assets, string projectHkx)
    {
        ArgumentNullException.ThrowIfNull(assets);
        if (string.IsNullOrEmpty(projectHkx))
            throw new ArgumentException("a project HKX path is required", nameof(projectHkx));
        IntPtr chain = IntPtr.Zero;
        using (var use = assets.Use())
        {
            Call.Check(RadicleNative.HkxProjectChainResolve(use.Pointer, projectHkx, &chain));
        }
        try
        {
            byte* rootBytes = null;
            nuint rootSize = 0;
            Call.Check(RadicleNative.HkxProjectChainRoot(chain, &rootBytes, &rootSize));
            var root = Call.TakeText(rootBytes, rootSize);

            nuint linkCount = 0;
            Call.Check(RadicleNative.HkxProjectChainLinkCount(chain, &linkCount));
            var links = new HkxChainLink[checked((int)linkCount)];
            for (var index = 0; index < links.Length; ++index) links[index] = ReadLink(chain, index, isAnimation: false);

            nuint animCount = 0;
            Call.Check(RadicleNative.HkxProjectChainAnimationCount(chain, &animCount));
            var animations = new HkxChainLink[checked((int)animCount)];
            for (var index = 0; index < animations.Length; ++index) animations[index] = ReadLink(chain, index, isAnimation: true);

            nuint problemCount = 0;
            Call.Check(RadicleNative.HkxProjectChainProblemCount(chain, &problemCount));
            var problems = new string[checked((int)problemCount)];
            for (var index = 0; index < problems.Length; ++index)
            {
                byte* bytes = null;
                nuint size = 0;
                Call.Check(RadicleNative.HkxProjectChainProblem(chain, (nuint)index, &bytes, &size));
                problems[index] = Call.TakeText(bytes, size);
            }

            nuint warningCount = 0;
            Call.Check(RadicleNative.HkxProjectChainWarningCount(chain, &warningCount));
            var warnings = new string[checked((int)warningCount)];
            for (var index = 0; index < warnings.Length; ++index)
            {
                byte* bytes = null;
                nuint size = 0;
                Call.Check(RadicleNative.HkxProjectChainWarning(chain, (nuint)index, &bytes, &size));
                warnings[index] = Call.TakeText(bytes, size);
            }

            return new HkxProjectChain {
                Root = root,
                Links = links,
                Animations = animations,
                Problems = problems,
                Warnings = warnings,
            };
        }
        finally
        {
            RadicleNative.HkxProjectChainDestroy(chain);
        }
    }

    private static unsafe HkxChainLink ReadLink(IntPtr chain, int index, bool isAnimation)
    {
        HkxChainLinkInfo info;
        if (isAnimation)
            Call.Check(RadicleNative.HkxProjectChainAnimationReadInfo(chain, (nuint)index, &info));
        else
            Call.Check(RadicleNative.HkxProjectChainLinkReadInfo(chain, (nuint)index, &info));
        return new HkxChainLink(
            LinkText(chain, index, 0, isAnimation),
            LinkText(chain, index, 1, isAnimation),
            LinkText(chain, index, 2, isAnimation),
            LinkText(chain, index, 3, isAnimation),
            info.Exists != 0,
            info.Blocked != 0,
            LinkText(chain, index, 4, isAnimation));
    }

    private static unsafe string LinkText(IntPtr chain, int index, int which, bool isAnimation)
    {
        byte* bytes = null;
        nuint size = 0;
        if (isAnimation)
            Call.Check(RadicleNative.HkxProjectChainAnimationText(chain, (nuint)index, which, &bytes, &size));
        else
            Call.Check(RadicleNative.HkxProjectChainLinkText(chain, (nuint)index, which, &bytes, &size));
        return Call.TakeText(bytes, size);
    }
}

// Invariant: 33 x 33 game-unit heights, row 0 south and column 0 west; MaterialCrcs is empty or one per height (0 is none).
public sealed record HkxTerrainCollision(float[] Heights, uint[] MaterialCrcs);

public sealed class HkxFile
{
    private HkxFile(IntPtr handle)
    {
        (Skeleton, SkeletonError) = Part<HkxSkeleton>(handle, ReadSkeleton);
        (Animation, AnimationError) = Part<HkxAnimation>(handle, ReadAnimation);
        (Binding, BindingError) = Part<HkxBinding>(handle, ReadBinding);
        (Motion, MotionError) = Part<HkxMotion>(handle, ReadMotion);
        (Behavior, BehaviorError) = Part<HkbGraph>(handle, HkbGraphReader.Read);
        (Project, ProjectError) = Part<HkxProject>(handle, ReadProject);
        (Character, CharacterError) = Part<HkxCharacter>(handle, ReadCharacter);
    }

    public HkxSkeleton? Skeleton { get; }

    public string? SkeletonError { get; }

    public HkxAnimation? Animation { get; }

    public string? AnimationError { get; }

    public HkxBinding? Binding { get; }

    public string? BindingError { get; }

    public HkxMotion? Motion { get; }

    public string? MotionError { get; }

    public HkbGraph? Behavior { get; }

    public string? BehaviorError { get; }

    public HkxProject? Project { get; }

    public string? ProjectError { get; }

    public HkxCharacter? Character { get; }

    public string? CharacterError { get; }

    // Requires one LAND MPCD payload; a record holds them in quadrant order SW, SE, NW, NE.
    public static unsafe HkxTerrainCollision ReadTerrainCollision(ReadOnlySpan<byte> payload)
    {
        if (payload.IsEmpty) throw new ArgumentException("an MPCD payload is not empty", nameof(payload));
        float* heights = null;
        uint* materials = null;
        nuint heightCount = 0;
        nuint materialCount = 0;
        fixed (byte* pointer = payload)
        {
            Call.Check(RadicleNative.HkxTerrainCollisionRead(pointer, (nuint)payload.Length, &heights, &heightCount, &materials, &materialCount));
        }
        return new HkxTerrainCollision(Call.TakeFloats(heights, heightCount), Call.TakeNodeRefs(materials, materialCount));
    }

    public static unsafe HkxFile FromBytes(ReadOnlySpan<byte> bytes)
    {
        if (bytes.IsEmpty) throw new ArgumentException("an HKX packfile needs at least a header", nameof(bytes));
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.HkxRead(pointer, (nuint)bytes.Length, &handle));
        }
        try
        {
            return new HkxFile(handle);
        }
        finally
        {
            RadicleNative.HkxDestroy(handle);
        }
    }

    private static (T? Value, string? Error) Part<T>(IntPtr handle, Func<IntPtr, T?> read) where T : class
    {
        try
        {
            return (read(handle), null);
        }
        catch (RadicleException error) when (error.Status == Status.ParseError)
        {
            return (null, error.Message);
        }
    }

    private static unsafe HkxSkeleton? ReadSkeleton(IntPtr handle)
    {
        nuint count = 0;
        if (!Call.Found(RadicleNative.HkxSkeletonBoneCount(handle, &count))) return null;
        byte* name = null;
        nuint nameSize = 0;
        Call.Check(RadicleNative.HkxSkeletonName(handle, &name, &nameSize));
        var skeletonName = Call.TakeText(name, nameSize);

        var bones = new HkxBone[checked((int)count)];
        for (var index = 0; index < bones.Length; ++index)
        {
            byte* boneName = null;
            nuint boneNameSize = 0;
            Call.Check(RadicleNative.HkxSkeletonBoneName(handle, (nuint)index, &boneName, &boneNameSize));
            var text = Call.TakeText(boneName, boneNameSize);
            short parent = 0;
            Call.Check(RadicleNative.HkxSkeletonBoneParent(handle, (nuint)index, &parent));
            HkxQsTransform pose;
            Call.Check(RadicleNative.HkxSkeletonBonePose(handle, (nuint)index, &pose));
            int locked = 0;
            Call.Check(RadicleNative.HkxSkeletonBoneLockTranslation(handle, (nuint)index, &locked));
            bones[index] = new HkxBone {
                Name = text,
                ParentIndex = parent,
                Translation = new Numerics.Vector3(pose.Translation[0], pose.Translation[1], pose.Translation[2]),
                Rotation = new Numerics.Quaternion(pose.Rotation[0], pose.Rotation[1], pose.Rotation[2], pose.Rotation[3]),
                Scale = new Numerics.Vector3(pose.Scale[0], pose.Scale[1], pose.Scale[2]),
                LockTranslation = locked != 0,
            };
        }
        float* values = null;
        nuint valueCount = 0;
        Call.Check(RadicleNative.HkxSkeletonReferenceFloats(handle, &values, &valueCount));
        var referenceFloats = Call.TakeFloats(values, valueCount);

        nuint slotCount = 0;
        Call.Check(RadicleNative.HkxSkeletonFloatSlotCount(handle, &slotCount));
        var slots = new string?[checked((int)slotCount)];
        for (var index = 0; index < slots.Length; ++index)
        {
            int named = 0;
            byte* slotBytes = null;
            nuint slotSize = 0;
            Call.Check(RadicleNative.HkxSkeletonFloatSlot(handle, (nuint)index, &named, &slotBytes, &slotSize));
            slots[index] = named != 0 ? Call.TakeText(slotBytes, slotSize) : null;
        }

        nuint frameCount = 0;
        Call.Check(RadicleNative.HkxSkeletonLocalFrameCount(handle, &frameCount));
        var frames = new HkxLocalFrame[checked((int)frameCount)];
        for (var index = 0; index < frames.Length; ++index)
        {
            short frameBone = 0;
            int hasFrame = 0;
            Call.Check(RadicleNative.HkxSkeletonLocalFrame(handle, (nuint)index, &frameBone, &hasFrame));
            frames[index] = new HkxLocalFrame(frameBone, hasFrame != 0);
        }

        nuint partitionCount = 0;
        Call.Check(RadicleNative.HkxSkeletonPartitionCount(handle, &partitionCount));
        var partitions = new HkxPartition[checked((int)partitionCount)];
        for (var index = 0; index < partitions.Length; ++index)
        {
            int named = 0;
            byte* partitionBytes = null;
            nuint partitionSize = 0;
            short start = 0;
            short boneCount = 0;
            Call.Check(RadicleNative.HkxSkeletonPartition(handle, (nuint)index, &named, &partitionBytes, &partitionSize, &start, &boneCount));
            partitions[index] = new HkxPartition(named != 0 ? Call.TakeText(partitionBytes, partitionSize) : null, start, boneCount);
        }
        return new HkxSkeleton
        {
            Name = skeletonName, Bones = bones, ReferenceFloats = referenceFloats, FloatSlots = slots,
            LocalFrames = frames, Partitions = partitions,
        };
    }

    private static unsafe HkxAnimation? ReadAnimation(IntPtr handle)
    {
        HkxAnimationHeader header;
        if (!Call.Found(RadicleNative.HkxReadAnimationHeader(handle, &header))) return null;
        byte* className = null;
        nuint classNameSize = 0;
        Call.Check(RadicleNative.HkxAnimationClassName(handle, &className, &classNameSize));
        var name = Call.TakeText(className, classNameSize);

        var tracks = new HkxAnimationTrack[checked((int)header.TrackCount)];
        for (var index = 0; index < tracks.Length; ++index) tracks[index] = ReadTrack(handle, (nuint)index);

        var annotationTracks = new HkxAnnotationTrack[checked((int)header.AnnotationTrackCount)];
        for (var index = 0; index < annotationTracks.Length; ++index) {
            annotationTracks[index] = ReadAnnotationTrack(handle, (nuint)index);
        }

        float* floats = null;
        nuint floatCount = 0;
        Call.Check(RadicleNative.HkxAnimationFloatTracks(handle, &floats, &floatCount));
        return new HkxAnimation {
            Kind = (HkxAnimationKind)header.Kind,
            ClassName = name,
            Type = header.Type,
            Duration = header.Duration,
            FrameCount = checked((int)header.FrameCount),
            FrameDuration = header.FrameDuration,
            FloatTrackCount = header.FloatTrackCount,
            BlockCount = checked((int)header.BlockCount),
            MaxFramesPerBlock = checked((int)header.BlockMaxFramesPerBlock),
            BlockDuration = header.BlockDuration,
            Tracks = tracks,
            AnnotationTracks = annotationTracks,
            FloatTracks = Call.TakeFloats(floats, floatCount),
        };
    }

    private static unsafe HkxAnimationTrack ReadTrack(IntPtr handle, nuint track)
    {
        HkxTrackFlags flags;
        Call.Check(RadicleNative.HkxAnimationTrackFlags(handle, track, &flags));
        var translations = Call.ReadFloats(handle, track, RadicleNative.HkxAnimationTrackTranslations);
        var rotations = Call.ReadFloats(handle, track, RadicleNative.HkxAnimationTrackRotations);
        var scales = Call.ReadFloats(handle, track, RadicleNative.HkxAnimationTrackScales);
        return new HkxAnimationTrack {
            Translations = Call.Reinterpret<Numerics.Vector3>(translations),
            Rotations = Call.Reinterpret<Numerics.Quaternion>(rotations),
            Scales = Call.Reinterpret<Numerics.Vector3>(scales),
            TranslationAnimated = new[] { flags.TranslationAnimated[0] != 0, flags.TranslationAnimated[1] != 0,
                                          flags.TranslationAnimated[2] != 0 },
            RotationAnimated = flags.RotationAnimated != 0,
            ScaleAnimated = new[] { flags.ScaleAnimated[0] != 0, flags.ScaleAnimated[1] != 0,
                                    flags.ScaleAnimated[2] != 0 },
        };
    }

    private static unsafe HkxAnnotationTrack ReadAnnotationTrack(IntPtr handle, nuint track)
    {
        byte* name = null;
        nuint nameSize = 0;
        Call.Check(RadicleNative.HkxAnimationAnnotationTrackName(handle, track, &name, &nameSize));
        var trackName = Call.TakeText(name, nameSize);
        nuint count = 0;
        Call.Check(RadicleNative.HkxAnimationAnnotationCount(handle, track, &count));
        var annotations = new HkxAnnotation[checked((int)count)];
        for (var index = 0; index < annotations.Length; ++index) {
            float time = 0;
            Call.Check(RadicleNative.HkxAnimationAnnotationTime(handle, track, (nuint)index, &time));
            byte* text = null;
            nuint textSize = 0;
            Call.Check(RadicleNative.HkxAnimationAnnotationText(handle, track, (nuint)index, &text, &textSize));
            annotations[index] = new HkxAnnotation { Time = time, Text = Call.TakeText(text, textSize) };
        }
        return new HkxAnnotationTrack { Name = trackName, Annotations = annotations };
    }

    private static unsafe HkxBinding? ReadBinding(IntPtr handle)
    {
        HkxBindingHeader header;
        if (!Call.Found(RadicleNative.HkxReadBindingHeader(handle, &header))) return null;
        byte* name = null;
        nuint nameSize = 0;
        Call.Check(RadicleNative.HkxBindingOriginalSkeletonName(handle, &name, &nameSize));
        var originalName = Call.TakeText(name, nameSize);
        short* indices = null;
        nuint indexCount = 0;
        Call.Check(RadicleNative.HkxBindingTransformTrackToBone(handle, &indices, &indexCount));
        var toBone = Call.TakeIndices(indices, indexCount);
        Call.Check(RadicleNative.HkxBindingFloatTrackToFloatSlot(handle, &indices, &indexCount));
        var floatSlots = Call.TakeIndices(indices, indexCount);
        Call.Check(RadicleNative.HkxBindingPartitions(handle, &indices, &indexCount));
        var partitions = Call.TakeIndices(indices, indexCount);
        return new HkxBinding {
            OriginalSkeletonName = originalName,
            AnimationOffset = header.HasAnimationOffset != 0 ? checked((long)header.AnimationOffset) : null,
            TransformTrackToBoneIndices = toBone,
            FloatTrackToFloatSlotIndices = floatSlots,
            PartitionIndices = partitions,
            BlendHint = header.BlendHint,
        };
    }

    private static unsafe HkxMotion? ReadMotion(IntPtr handle)
    {
        HkxMotionHeader header;
        if (!Call.Found(RadicleNative.HkxReadMotionHeader(handle, &header))) return null;
        float* values = null;
        nuint count = 0;
        Call.Check(RadicleNative.HkxMotionSamples(handle, &values, &count));
        return new HkxMotion {
            Kind = (HkxMotionKind)header.Kind,
            Duration = header.Duration,
            Up = new Numerics.Vector3(header.Up[0], header.Up[1], header.Up[2]),
            Forward = new Numerics.Vector3(header.Forward[0], header.Forward[1], header.Forward[2]),
            Samples = Call.Reinterpret<Numerics.Vector4>(Call.TakeFloats(values, count)),
            NetTranslation = new Numerics.Vector3(header.NetTranslation[0], header.NetTranslation[1],
                                                  header.NetTranslation[2]),
            NetTurnRadians = header.NetTurnRadians,
            MeanPlanarSpeed = header.MeanPlanarSpeed,
            MeanTurnRate = header.MeanTurnRate,
        };
    }

    private static unsafe HkxProject? ReadProject(IntPtr handle)
    {
        nuint count = 0;
        if (!Call.Found(RadicleNative.HkxProjectCharacterCount(handle, &count))) return null;
        var characters = new string[checked((int)count)];
        for (var index = 0; index < characters.Length; ++index)
        {
            byte* bytes = null;
            nuint size = 0;
            Call.Check(RadicleNative.HkxProjectCharacterName(handle, (nuint)index, &bytes, &size));
            characters[index] = Call.TakeText(bytes, size);
        }
        return new HkxProject { CharacterFilenames = characters };
    }

    private static unsafe HkxCharacter? ReadCharacter(IntPtr handle)
    {
        byte* behaviorBytes = null;
        nuint behaviorSize = 0;
        if (!Call.Found(RadicleNative.HkxCharacterBehaviorName(handle, &behaviorBytes, &behaviorSize))) return null;
        var behavior = Call.TakeText(behaviorBytes, behaviorSize);

        byte* rigBytes = null;
        nuint rigSize = 0;
        Call.Check(RadicleNative.HkxCharacterRigName(handle, &rigBytes, &rigSize));
        var rig = Call.TakeText(rigBytes, rigSize);

        nuint count = 0;
        Call.Check(RadicleNative.HkxCharacterAnimationCount(handle, &count));
        var animations = new string[checked((int)count)];
        for (var index = 0; index < animations.Length; ++index)
        {
            byte* bytes = null;
            nuint size = 0;
            Call.Check(RadicleNative.HkxCharacterAnimationName(handle, (nuint)index, &bytes, &size));
            animations[index] = Call.TakeText(bytes, size);
        }
        return new HkxCharacter {
            BehaviorFilename = behavior,
            RigName = rig,
            Animations = animations,
        };
    }
}

public enum HkxScalarKind
{
    Bool = 0,
    Int8 = 1,
    Uint8 = 2,
    Int16 = 3,
    Uint16 = 4,
    Int32 = 5,
    Uint32 = 6,
    Real = 7,
}

public sealed record HkxScalarMember(string Name, string Type, HkxScalarKind Kind, bool IsEnum, bool IsFlags, uint Offset,
                                     uint Size, string Value, string EnumName);

public static unsafe class HkxScalarEdit
{
    public static HkxScalarMember[] List(ReadOnlySpan<byte> packfile, int objectIndex)
    {
        Require(packfile, objectIndex);
        IntPtr list = IntPtr.Zero;
        fixed (byte* pointer = packfile)
        {
            Call.Check(RadicleNative.HkxScalarListRead(pointer, (nuint)packfile.Length, (nuint)objectIndex, &list));
        }
        try
        {
            nuint count;
            Call.Check(RadicleNative.HkxScalarListCount(list, &count));
            var rows = new HkxScalarMember[checked((int)count)];
            for (var index = 0; index < rows.Length; ++index)
            {
                HkxScalarInfo info;
                Call.Check(RadicleNative.HkxScalarListReadInfo(list, (nuint)index, &info));
                rows[index] = new HkxScalarMember(Text(list, index, 0), Text(list, index, 1), (HkxScalarKind)info.Kind,
                                                  info.IsEnum != 0, info.IsFlags != 0, info.Offset, info.Size,
                                                  Text(list, index, 2), Text(list, index, 3));
            }

            return rows;
        }
        finally
        {
            RadicleNative.HkxScalarListDestroy(list);
        }
    }

    public static byte[] Set(ReadOnlySpan<byte> packfile, int objectIndex, string member, string value)
    {
        Require(packfile, objectIndex);
        ArgumentNullException.ThrowIfNull(member);
        ArgumentNullException.ThrowIfNull(value);
        byte* bytes = null;
        nuint size = 0;
        fixed (byte* pointer = packfile)
        {
            Call.Check(RadicleNative.HkxSetScalar(pointer, (nuint)packfile.Length, (nuint)objectIndex, member, value,
                                                  &bytes, &size));
        }

        return Call.TakeBytes(bytes, size);
    }

    private static void Require(ReadOnlySpan<byte> packfile, int objectIndex)
    {
        if (packfile.IsEmpty) throw new ArgumentException("an HKX packfile needs at least a header", nameof(packfile));
        if (objectIndex < 0) throw new ArgumentOutOfRangeException(nameof(objectIndex));
    }

    private static string Text(IntPtr list, int index, int which)
    {
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.HkxScalarListText(list, (nuint)index, which, &bytes, &size));
        return Call.TakeText(bytes, size);
    }
}

public enum HkbVariableType
{
    Bool = 0,
    Int8 = 1,
    Int16 = 2,
    Int32 = 3,
    Real = 4,
    Pointer = 5,
    Vector3 = 6,
    Vector4 = 7,
    Quaternion = 8,
}

public enum HkbNodeKind
{
    Other = 0,
    StateMachine = 1,
    Blender = 2,
    Clip = 3,
    Selector = 4,
    Layer = 5,
    PoseMatching = 6,
    ModifierGenerator = 7,
    StateTagging = 8,
    CyclicBlendTransition = 9,
    OffsetAnimation = 10,
    BehaviorGraphSwap = 11,
    BoneSwitch = 12,
    BehaviorReference = 13,
    GamebryoSequence = 14,
    DynamicAnimationTagging = 15,
    ReferencePose = 16,
}

public enum HkbEdgeRole
{
    Wrapped = 1,
    OffsetClip = 2,
    Selected = 3,
    Layer = 4,
    BoneSwitchChild = 5,
    BlendChild = 6,
}

public enum HkbConditionKind
{
    None = 0,
    Expression = 1,
    String = 2,
    Other = 3,
}

public enum HkbOwnerKind
{
    StateMachine = 1,
    State = 2,
    Blender = 3,
    BlendChild = 4,
    Clip = 5,
}

public sealed record HkbEvent(string Name, uint Flags);

public sealed record HkbVariable(string Name, int Type, int Role, uint RoleFlags, uint Word, int IntValue,
                                 float RealValue, Numerics.Vector4? Vector)
{
    public HkbVariableType Kind => (HkbVariableType)Type;
}

public sealed record HkbNode(int Object, string ClassName, string Name, HkbNodeKind Kind, int KindIndex);

public sealed record HkbTimeInterval(int EnterEventId, int ExitEventId, float EnterTime, float ExitTime);

public sealed record HkbTransition(int StateMachine, int State, int EventId, int ToStateId, int FromNestedStateId,
                                   int ToNestedStateId, int Priority, uint Flags, HkbTimeInterval TriggerInterval,
                                   HkbTimeInterval InitiateInterval, int EffectNode, HkbConditionKind ConditionKind,
                                   string Condition, string ConditionClass);

public sealed record HkbState(int StateMachine, string Name, int StateId, float Probability, bool Enable,
                              int GeneratorNode, int FirstTransition, int TransitionCount);

public sealed record HkbNotify(int State, bool Exit, int EventId, string Payload);

public sealed record HkbStateMachine(int Node, int StartStateId, int ChangeEventId, int ReturnToPreviousEventId,
                                     int RandomTransitionEventId, int NextHigherEventId, int NextLowerEventId,
                                     int SyncVariableIndex, int StartStateMode, int SelfTransitionMode, int FirstState,
                                     int StateCount, int FirstWildcard, int WildcardCount);

public sealed record HkbBlender(int Node, float BlendParameter, float MinCyclicBlendParameter,
                                float MaxCyclicBlendParameter, int IndexOfSyncMasterChild, int Flags, bool Parametric,
                                bool SubtractLastChild, int BlendParameterVariable, bool Resolved, int FirstChild,
                                int ChildCount);

public sealed record HkbBlendChild(int Blender, int GeneratorNode, float Weight, float WorldFromModelWeight,
                                   bool HasBoneWeights, int WeightVariable, float Contribution);

public sealed record HkbClipTrigger(float LocalTime, int EventId, bool RelativeToEndOfClip, bool Acyclic,
                                    bool IsAnnotation);

public sealed record HkbClip(int Node, string Animation, string AnimationBundle, int Mode, uint Flags, float StartTime,
                             float PlaybackSpeed, float CropStart, float CropEnd, float EnforcedDuration,
                             HkbClipTrigger[] Triggers);

public sealed record HkbEffect(int Node, float Duration, float StartFraction, uint Flags, int EndMode, int BlendCurve);

public sealed record HkbGamebryoSequence(int Node, string Sequence, int BlendModeFunction, float Percent,
                                         int UseTimePercentage, float TimePercent);

public sealed record HkbEdge(int Parent, int Child, HkbEdgeRole Role, int Slot, float Weight, bool HasBoneWeights);

public sealed record HkbBinding(HkbOwnerKind OwnerKind, int OwnerIndex, string MemberPath, int VariableIndex,
                                int BitIndex, int BindingType);

public sealed class HkbGraph
{
    public required string Name { get; init; }

    public required int RootNode { get; init; }

    public required HkbEvent[] Events { get; init; }

    public required HkbVariable[] Variables { get; init; }

    public required HkbNode[] Nodes { get; init; }

    public required HkbStateMachine[] StateMachines { get; init; }

    public required HkbState[] States { get; init; }

    public required HkbTransition[] Transitions { get; init; }

    public required HkbBlender[] Blenders { get; init; }

    public required HkbBlendChild[] BlendChildren { get; init; }

    public required HkbClip[] Clips { get; init; }

    public required HkbBinding[] Bindings { get; init; }

    public required HkbEdge[] Edges { get; init; }

    public required HkbEffect[] Effects { get; init; }

    public HkbGamebryoSequence[] Sequences { get; init; } = Array.Empty<HkbGamebryoSequence>();

    public HkbNotify[] Notifies { get; init; } = Array.Empty<HkbNotify>();

    public required string[] Diagnostics { get; init; }

    public string? EventName(int id) => id >= 0 && id < Events.Length ? Events[id].Name : null;

    public string? VariableName(int index) => index >= 0 && index < Variables.Length ? Variables[index].Name : null;

    public HkbNode? NodeAt(int index) => index >= 0 && index < Nodes.Length ? Nodes[index] : null;

    public IEnumerable<HkbState> StatesOf(HkbStateMachine machine) =>
        States.Skip(machine.FirstState).Take(machine.StateCount);

    public IEnumerable<HkbTransition> TransitionsOf(HkbState state) =>
        Transitions.Skip(state.FirstTransition).Take(state.TransitionCount);

    public IEnumerable<HkbTransition> WildcardsOf(HkbStateMachine machine) =>
        Transitions.Skip(machine.FirstWildcard).Take(machine.WildcardCount);

    public IEnumerable<HkbBlendChild> ChildrenOf(HkbBlender blender) =>
        BlendChildren.Skip(blender.FirstChild).Take(blender.ChildCount);

    public IEnumerable<HkbEdge> EdgesOf(int node) => Edges.Where(edge => edge.Parent == node);

    public HkbEffect? EffectOf(int node) => Effects.FirstOrDefault(effect => effect.Node == node);

    public HkbGamebryoSequence? SequenceOf(int node) => Sequences.FirstOrDefault(sequence => sequence.Node == node);
}

internal static unsafe class HkbGraphReader
{
    private delegate Status TextReader(IntPtr hkx, nuint index, byte** bytes, nuint* size);

    private static string Text(IntPtr handle, int index, TextReader read)
    {
        byte* bytes = null;
        nuint size = 0;
        Call.Check(read(handle, (nuint)index, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    private static T[] Table<T>(nuint count, Func<int, T> read)
    {
        var rows = new T[checked((int)count)];
        for (var index = 0; index < rows.Length; ++index) rows[index] = read(index);
        return rows;
    }

    public static HkbGraph? Read(IntPtr handle)
    {
        HkxBehaviorSummary summary;
        if (!Call.Found(RadicleNative.HkxBehaviorReadSummary(handle, &summary))) return null;
        byte* name = null;
        nuint nameSize = 0;
        Call.Check(RadicleNative.HkxBehaviorGraphName(handle, &name, &nameSize));
        var graphName = Call.TakeText(name, nameSize);

        return new HkbGraph {
            Name = graphName,
            RootNode = summary.RootNode,
            Events = Table(summary.EventCount, index => ReadEvent(handle, index)),
            Variables = Table(summary.VariableCount, index => ReadVariable(handle, index)),
            Nodes = Table(summary.NodeCount, index => ReadNode(handle, index)),
            StateMachines = Table(summary.StateMachineCount, index => ReadStateMachine(handle, index)),
            States = Table(summary.StateCount, index => ReadState(handle, index)),
            Transitions = Table(summary.TransitionCount, index => ReadTransition(handle, index)),
            Blenders = Table(summary.BlenderCount, index => ReadBlender(handle, index)),
            BlendChildren = Table(summary.BlendChildCount, index => ReadBlendChild(handle, index)),
            Clips = Table(summary.ClipCount, index => ReadClip(handle, index)),
            Bindings = Table(summary.BindingCount, index => ReadBinding(handle, index)),
            Edges = ReadEdges(handle),
            Effects = ReadEffects(handle),
            Sequences = ReadSequences(handle),
            Notifies = ReadNotifies(handle),
            Diagnostics = Table(summary.DiagnosticCount,
                                index => Text(handle, index, RadicleNative.HkxBehaviorDiagnostic)),
        };
    }

    private static HkbEdge[] ReadEdges(IntPtr handle)
    {
        nuint count;
        Call.Check(RadicleNative.HkxBehaviorEdgeCount(handle, &count));
        return Table(count, index => ReadEdge(handle, index));
    }

    private static HkbEffect[] ReadEffects(IntPtr handle)
    {
        nuint count;
        Call.Check(RadicleNative.HkxBehaviorEffectCount(handle, &count));
        return Table(count, index => ReadEffect(handle, index));
    }

    private static HkbEffect ReadEffect(IntPtr handle, int index)
    {
        HkxBehaviorEffectInfo info;
        Call.Check(RadicleNative.HkxBehaviorEffectReadInfo(handle, (nuint)index, &info));
        return new HkbEffect(checked((int)info.Node), info.Duration, info.StartFraction, info.Flags, info.EndMode,
                             info.BlendCurve);
    }

    private static HkbGamebryoSequence[] ReadSequences(IntPtr handle)
    {
        nuint count;
        Call.Check(RadicleNative.HkxBehaviorSequenceCount(handle, &count));
        return Table(count, index => ReadSequence(handle, index));
    }

    private static HkbGamebryoSequence ReadSequence(IntPtr handle, int index)
    {
        HkxBehaviorSequenceInfo info;
        Call.Check(RadicleNative.HkxBehaviorSequenceReadInfo(handle, (nuint)index, &info));
        return new HkbGamebryoSequence(checked((int)info.Node), Text(handle, index, RadicleNative.HkxBehaviorSequenceName),
                                       info.BlendModeFunction, info.Percent, info.UseTimePercentage, info.TimePercent);
    }

    private static HkbNotify[] ReadNotifies(IntPtr handle)
    {
        nuint count;
        Call.Check(RadicleNative.HkxBehaviorNotifyCount(handle, &count));
        return Table(count, index => ReadNotify(handle, index));
    }

    private static HkbNotify ReadNotify(IntPtr handle, int index)
    {
        HkxBehaviorNotifyInfo info;
        Call.Check(RadicleNative.HkxBehaviorNotifyReadInfo(handle, (nuint)index, &info));
        return new HkbNotify(checked((int)info.State), info.Exit != 0, info.EventId,
                             Text(handle, index, RadicleNative.HkxBehaviorNotifyPayload));
    }

    private static HkbEdge ReadEdge(IntPtr handle, int index)
    {
        HkxBehaviorEdgeInfo info;
        Call.Check(RadicleNative.HkxBehaviorEdgeReadInfo(handle, (nuint)index, &info));
        return new HkbEdge(checked((int)info.Parent), info.Child, (HkbEdgeRole)info.Role, info.Slot, info.Weight,
                           info.HasBoneWeights != 0);
    }

    private static HkbEvent ReadEvent(IntPtr handle, int index)
    {
        HkxBehaviorEventInfo info;
        Call.Check(RadicleNative.HkxBehaviorEventReadInfo(handle, (nuint)index, &info));
        return new HkbEvent(Text(handle, index, RadicleNative.HkxBehaviorEventName), info.Flags);
    }

    private static HkbVariable ReadVariable(IntPtr handle, int index)
    {
        HkxBehaviorVariableInfo info;
        Call.Check(RadicleNative.HkxBehaviorVariableReadInfo(handle, (nuint)index, &info));
        Numerics.Vector4? vector = info.HasVector != 0
            ? new Numerics.Vector4(info.Vector[0], info.Vector[1], info.Vector[2], info.Vector[3])
            : null;
        return new HkbVariable(Text(handle, index, RadicleNative.HkxBehaviorVariableName), info.Type, info.Role,
                               info.RoleFlags, info.Word, info.IntValue, info.RealValue, vector);
    }

    private static HkbNode ReadNode(IntPtr handle, int index)
    {
        HkxBehaviorNodeInfo info;
        Call.Check(RadicleNative.HkxBehaviorNodeReadInfo(handle, (nuint)index, &info));
        return new HkbNode(checked((int)info.Object), Text(handle, index, RadicleNative.HkxBehaviorNodeClass),
                           Text(handle, index, RadicleNative.HkxBehaviorNodeName), (HkbNodeKind)info.Kind,
                           checked((int)info.KindIndex));
    }

    private static HkbStateMachine ReadStateMachine(IntPtr handle, int index)
    {
        HkxBehaviorStateMachineInfo info;
        Call.Check(RadicleNative.HkxBehaviorStateMachineReadInfo(handle, (nuint)index, &info));
        return new HkbStateMachine(checked((int)info.Node), info.StartStateId, info.ChangeEventId,
                                   info.ReturnToPreviousEventId, info.RandomTransitionEventId, info.NextHigherEventId,
                                   info.NextLowerEventId, info.SyncVariableIndex, info.StartStateMode,
                                   info.SelfTransitionMode, checked((int)info.FirstState),
                                   checked((int)info.StateCount), checked((int)info.FirstWildcard),
                                   checked((int)info.WildcardCount));
    }

    private static HkbState ReadState(IntPtr handle, int index)
    {
        HkxBehaviorStateInfo info;
        Call.Check(RadicleNative.HkxBehaviorStateReadInfo(handle, (nuint)index, &info));
        return new HkbState(checked((int)info.StateMachine), Text(handle, index, RadicleNative.HkxBehaviorStateName),
                            info.StateId, info.Probability, info.Enable != 0, info.GeneratorNode,
                            checked((int)info.FirstTransition), checked((int)info.TransitionCount));
    }

    private static HkbTransition ReadTransition(IntPtr handle, int index)
    {
        HkxBehaviorTransitionInfo info;
        Call.Check(RadicleNative.HkxBehaviorTransitionReadInfo(handle, (nuint)index, &info));
        return new HkbTransition(
            checked((int)info.StateMachine), info.State, info.EventId, info.ToStateId, info.FromNestedStateId,
            info.ToNestedStateId, info.Priority, info.Flags,
            new HkbTimeInterval(info.TriggerEnterEventId, info.TriggerExitEventId, info.TriggerEnterTime,
                                info.TriggerExitTime),
            new HkbTimeInterval(info.InitiateEnterEventId, info.InitiateExitEventId, info.InitiateEnterTime,
                                info.InitiateExitTime),
            info.EffectNode, (HkbConditionKind)info.ConditionKind,
            Text(handle, index, RadicleNative.HkxBehaviorTransitionCondition),
            Text(handle, index, RadicleNative.HkxBehaviorTransitionConditionClass));
    }

    private static HkbBlender ReadBlender(IntPtr handle, int index)
    {
        HkxBehaviorBlenderInfo info;
        Call.Check(RadicleNative.HkxBehaviorBlenderReadInfo(handle, (nuint)index, &info));
        return new HkbBlender(checked((int)info.Node), info.BlendParameter, info.MinCyclicBlendParameter,
                              info.MaxCyclicBlendParameter, info.IndexOfSyncMasterChild, info.Flags,
                              info.Parametric != 0, info.SubtractLastChild != 0, info.BlendParameterVariable,
                              info.Resolved != 0, checked((int)info.FirstChild), checked((int)info.ChildCount));
    }

    private static HkbBlendChild ReadBlendChild(IntPtr handle, int index)
    {
        HkxBehaviorBlendChildInfo info;
        Call.Check(RadicleNative.HkxBehaviorBlendChildReadInfo(handle, (nuint)index, &info));
        return new HkbBlendChild(checked((int)info.Blender), info.GeneratorNode, info.Weight,
                                 info.WorldFromModelWeight, info.HasBoneWeights != 0, info.WeightVariable,
                                 info.Contribution);
    }

    private static HkbClip ReadClip(IntPtr handle, int index)
    {
        HkxBehaviorClipInfo info;
        Call.Check(RadicleNative.HkxBehaviorClipReadInfo(handle, (nuint)index, &info));
        var triggers = new HkbClipTrigger[checked((int)info.TriggerCount)];
        for (var trigger = 0; trigger < triggers.Length; ++trigger)
        {
            HkxBehaviorClipTriggerInfo row;
            Call.Check(RadicleNative.HkxBehaviorClipTriggerReadInfo(handle, (nuint)index, (nuint)trigger, &row));
            triggers[trigger] = new HkbClipTrigger(row.LocalTime, row.EventId, row.RelativeToEndOfClip != 0,
                                                   row.Acyclic != 0, row.IsAnnotation != 0);
        }
        return new HkbClip(checked((int)info.Node), Text(handle, index, RadicleNative.HkxBehaviorClipAnimation),
                           Text(handle, index, RadicleNative.HkxBehaviorClipBundle), info.Mode, info.Flags,
                           info.StartTime, info.PlaybackSpeed, info.CropStart, info.CropEnd, info.EnforcedDuration,
                           triggers);
    }

    private static HkbBinding ReadBinding(IntPtr handle, int index)
    {
        HkxBehaviorBindingInfo info;
        Call.Check(RadicleNative.HkxBehaviorBindingReadInfo(handle, (nuint)index, &info));
        return new HkbBinding((HkbOwnerKind)info.OwnerKind, checked((int)info.OwnerIndex),
                              Text(handle, index, RadicleNative.HkxBehaviorBindingMemberPath), info.VariableIndex,
                              info.BitIndex, info.BindingType);
    }
}

public readonly record struct HkxPlainPose(Numerics.Vector3 Translation, Numerics.Quaternion Rotation, Numerics.Vector3 Scale);

public sealed class HkxPlainTrack
{
    public required int Bone { get; init; }

    public required Numerics.Vector3[] Translations { get; init; }

    public required Numerics.Quaternion[] Rotations { get; init; }

    public required Numerics.Vector3[] Scales { get; init; }
}

public sealed class HkxPlainEvent
{
    public required float Time { get; init; }

    public required string Name { get; init; }
}

public sealed class HkxPlainRootMotion
{
    public required HkxMotionKind Kind { get; init; }

    public required Numerics.Vector4[] Deltas { get; init; }

    public required Numerics.Vector3 NetTranslation { get; init; }

    public required float NetYaw { get; init; }

    public required float MeanPlanarSpeed { get; init; }

    public required float MeanTurnRate { get; init; }
}

public sealed class HkxPlainClip
{
    public required float Length { get; init; }

    public required float Rate { get; init; }

    public required bool Loop { get; init; }

    public required int KeyCount { get; init; }

    public required HkxPlainTrack[] Tracks { get; init; }

    public required HkxPlainEvent[] Events { get; init; }

    public required HkxPlainRootMotion RootMotion { get; init; }
}

public sealed class HkxClipRole
{
    public required string Role { get; init; }

    public required string Entry { get; init; }

    public required bool Loop { get; init; }

    public required float PlaybackSpeed { get; init; }
}

public static class HkxPlain
{
    public static unsafe HkxPlainPose[] SkeletonRest(ReadOnlySpan<byte> skeletonFile)
    {
        var skeleton = Open(skeletonFile);
        try
        {
            float* values = null;
            nuint count = 0;
            Call.Check(RadicleNative.HkxPlainSkeletonRest(skeleton, &values, &count));
            var floats = Call.TakeFloats(values, count);
            var poses = new HkxPlainPose[floats.Length / 10];
            for (var bone = 0; bone < poses.Length; ++bone)
            {
                var at = bone * 10;
                poses[bone] = new HkxPlainPose(new Numerics.Vector3(floats[at], floats[at + 1], floats[at + 2]),
                                               new Numerics.Quaternion(floats[at + 3], floats[at + 4], floats[at + 5], floats[at + 6]),
                                               new Numerics.Vector3(floats[at + 7], floats[at + 8], floats[at + 9]));
            }
            return poses;
        }
        finally
        {
            RadicleNative.HkxDestroy(skeleton);
        }
    }

    public static unsafe HkxPlainClip Sample(ReadOnlySpan<byte> skeletonFile, ReadOnlySpan<byte> clipFile, float rate = 0, bool loop = false)
    {
        var skeleton = Open(skeletonFile);
        try
        {
            var clip = Open(clipFile);
            try
            {
                IntPtr sampled = IntPtr.Zero;
                Call.Check(RadicleNative.HkxPlainClipSample(skeleton, clip, rate, loop ? 1 : 0, &sampled));
                try
                {
                    return Read(sampled);
                }
                finally
                {
                    RadicleNative.HkxPlainClipDestroy(sampled);
                }
            }
            finally
            {
                RadicleNative.HkxDestroy(clip);
            }
        }
        finally
        {
            RadicleNative.HkxDestroy(skeleton);
        }
    }

    public static unsafe HkxClipRole[] ClipRoles(ReadOnlySpan<byte> behaviorFile, string? animationRoot = null, string? directory = null)
    {
        var behavior = Open(behaviorFile);
        try
        {
            IntPtr roles = IntPtr.Zero;
            if (!Call.Found(RadicleNative.HkxClipRolesRead(behavior, animationRoot, directory, &roles))) return Array.Empty<HkxClipRole>();
            try
            {
                nuint count = 0;
                Call.Check(RadicleNative.HkxClipRolesCount(roles, &count));
                var result = new HkxClipRole[checked((int)count)];
                for (var index = 0; index < result.Length; ++index)
                {
                    byte* name = null;
                    nuint nameSize = 0;
                    Call.Check(RadicleNative.HkxClipRoleName(roles, (nuint)index, &name, &nameSize));
                    var roleName = Call.TakeText(name, nameSize);
                    byte* entry = null;
                    nuint entrySize = 0;
                    Call.Check(RadicleNative.HkxClipRoleEntry(roles, (nuint)index, &entry, &entrySize));
                    var entryPath = Call.TakeText(entry, entrySize);
                    HkxClipRoleInfo info;
                    Call.Check(RadicleNative.HkxClipRoleReadInfo(roles, (nuint)index, &info));
                    result[index] = new HkxClipRole {
                        Role = roleName,
                        Entry = entryPath,
                        Loop = info.Loop != 0,
                        PlaybackSpeed = info.PlaybackSpeed,
                    };
                }
                return result;
            }
            finally
            {
                RadicleNative.HkxClipRolesDestroy(roles);
            }
        }
        finally
        {
            RadicleNative.HkxDestroy(behavior);
        }
    }

    private static unsafe IntPtr Open(ReadOnlySpan<byte> bytes)
    {
        if (bytes.IsEmpty) throw new ArgumentException("an HKX packfile needs at least a header", nameof(bytes));
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.HkxRead(pointer, (nuint)bytes.Length, &handle));
        }
        return handle;
    }

    private static unsafe HkxPlainClip Read(IntPtr clip)
    {
        HkxPlainClipInfo info;
        Call.Check(RadicleNative.HkxPlainClipReadInfo(clip, &info));
        var tracks = new HkxPlainTrack[checked((int)info.TrackCount)];
        for (var index = 0; index < tracks.Length; ++index)
        {
            int bone = 0;
            Call.Check(RadicleNative.HkxPlainClipTrackBone(clip, (nuint)index, &bone));
            tracks[index] = new HkxPlainTrack {
                Bone = bone,
                Translations = Call.Reinterpret<Numerics.Vector3>(Call.ReadFloats(clip, (nuint)index, TranslationReader)),
                Rotations = Call.Reinterpret<Numerics.Quaternion>(Call.ReadFloats(clip, (nuint)index, RotationReader)),
                Scales = Call.Reinterpret<Numerics.Vector3>(Call.ReadFloats(clip, (nuint)index, ScaleReader)),
            };
        }

        var events = new HkxPlainEvent[checked((int)info.EventCount)];
        for (var index = 0; index < events.Length; ++index)
        {
            float time = 0;
            Call.Check(RadicleNative.HkxPlainClipEventTime(clip, (nuint)index, &time));
            byte* name = null;
            nuint nameSize = 0;
            Call.Check(RadicleNative.HkxPlainClipEventName(clip, (nuint)index, &name, &nameSize));
            events[index] = new HkxPlainEvent { Time = time, Name = Call.TakeText(name, nameSize) };
        }

        var kind = (HkxMotionKind)info.RootMotionKind;
        var deltas = Array.Empty<Numerics.Vector4>();
        if (kind == HkxMotionKind.Default)
        {
            float* values = null;
            nuint count = 0;
            Call.Check(RadicleNative.HkxPlainClipRootMotion(clip, &values, &count));
            deltas = Call.Reinterpret<Numerics.Vector4>(Call.TakeFloats(values, count));
        }

        return new HkxPlainClip {
            Length = info.Length,
            Rate = info.Rate,
            Loop = info.Loop != 0,
            KeyCount = checked((int)info.KeyCount),
            Tracks = tracks,
            Events = events,
            RootMotion = new HkxPlainRootMotion {
                Kind = kind,
                Deltas = deltas,
                NetTranslation = new Numerics.Vector3(info.RootNetTranslation[0], info.RootNetTranslation[1], info.RootNetTranslation[2]),
                NetYaw = info.RootNetYaw,
                MeanPlanarSpeed = info.RootMeanPlanarSpeed,
                MeanTurnRate = info.RootMeanTurnRate,
            },
        };
    }

    private static unsafe Status TranslationReader(IntPtr clip, nuint track, float** values, nuint* count) =>
        RadicleNative.HkxPlainClipTrackTranslations(clip, track, values, count);

    private static unsafe Status RotationReader(IntPtr clip, nuint track, float** values, nuint* count) =>
        RadicleNative.HkxPlainClipTrackRotations(clip, track, values, count);

    private static unsafe Status ScaleReader(IntPtr clip, nuint track, float** values, nuint* count) =>
        RadicleNative.HkxPlainClipTrackScales(clip, track, values, count);
}
